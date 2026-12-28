/**************************************************************************/
/*  viewport.cpp                                                          */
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

#include "viewport.h"
#include "viewport.compat.inc"

STATIC_ASSERT_INCOMPLETE_TYPE(class, RenderingServer);

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/debugger/engine_debugger.h"
#include "core/input/input.h"
#include "core/io/config_file.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/pair.h"
#include "core/templates/sort_array.h"
#include "scene/2d/node_2d.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/control.h"
#include "scene/gui/label.h"
#include "scene/gui/popup.h"
#include "scene/gui/subviewport_container.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/dpi_texture.h"
#include "scene/resources/mesh.h"
#include "scene/resources/text_line.h"
#include "scene/resources/world_2d.h"
#include "servers/audio/audio_server.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_server_enums.h"
#include "servers/rendering/rendering_server_globals.h"

#ifndef _2D_DISABLED
#include "scene/2d/audio_listener_2d.h"
#include "scene/2d/camera_2d.h"
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_listener_3d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/world_environment.h"
#include "scene/resources/3d/world_3d.h"
#endif // _3D_DISABLED

#ifndef PHYSICS_2D_DISABLED
#include "scene/2d/physics/collision_object_2d.h"
#include "servers/physics_2d/direct_states/physics_direct_space_state_2d.h"
#include "servers/physics_2d/physics_server_2d.h"
#endif // PHYSICS_2D_DISABLED

#ifndef PHYSICS_3D_DISABLED
#include "scene/3d/physics/collision_object_3d.h"
#include "servers/physics_3d/physics_server_3d.h"
#endif // PHYSICS_3D_DISABLED

#ifndef XR_DISABLED
#include "servers/rendering/rendering_server_globals.h"
#include "servers/xr/xr_interface.h"
#include "servers/xr/xr_server.h"
#endif // XR_DISABLED

void ViewportTexture::setup_local_to_scene() {
	// For the same target viewport, setup is only allowed once to prevent multiple free or multiple creations.
	if (!vp_changed) {
		return;
	}

	if (vp_pending) {
		return;
	}

	Node *loc_scene = get_local_scene();
	if (!loc_scene) {
		return;
	}

	if (vp) {
		vp->viewport_textures.erase(this);
		vp = nullptr;
	}

	if (loc_scene->is_ready()) {
		_setup_local_to_scene(loc_scene);
	} else {
		loc_scene->connect(SceneStringName(ready), callable_mp(this, &ViewportTexture::_setup_local_to_scene).bind(loc_scene), CONNECT_ONE_SHOT);
		vp_pending = true;
	}
}

void ViewportTexture::reset_local_to_scene() {
	vp_changed = true;

	if (vp) {
		vp->viewport_textures.erase(this);
		vp = nullptr;
	}

	if (proxy.is_valid() && proxy_ph.is_null()) {
		proxy_ph = RS::get_singleton()->texture_2d_placeholder_create();
		RS::get_singleton()->texture_proxy_update(proxy, proxy_ph);
	}
}

void ViewportTexture::set_viewport_path_in_scene(const NodePath &p_path) {
	if (path == p_path) {
		return;
	}

	path = p_path;

	reset_local_to_scene();

	if (get_local_scene() && !path.is_empty()) {
		setup_local_to_scene();
	} else {
		if (path.is_empty()) {
			vp_changed = false;
		}
		emit_changed();
	}
}

NodePath ViewportTexture::get_viewport_path_in_scene() const {
	return path;
}

int ViewportTexture::get_width() const {
	if (!vp) {
		_err_print_viewport_not_set();
		return 0;
	}
	return vp->_get_texture_size().width;
}

int ViewportTexture::get_height() const {
	if (!vp) {
		_err_print_viewport_not_set();
		return 0;
	}
	return vp->_get_texture_size().height;
}

Size2 ViewportTexture::get_size() const {
	if (!vp) {
		_err_print_viewport_not_set();
		return Size2();
	}
	return vp->_get_texture_size();
}

RID ViewportTexture::get_rid() const {
	if (proxy.is_null()) {
		proxy_ph = RS::get_singleton()->texture_2d_placeholder_create();
		proxy = RS::get_singleton()->texture_proxy_create(proxy_ph);
	}
	return proxy;
}

bool ViewportTexture::has_alpha() const {
	return false;
}

Ref<Image> ViewportTexture::get_image() const {
	if (!vp) {
		_err_print_viewport_not_set();
		return Ref<Image>();
	}
	return RS::get_singleton()->texture_2d_get(vp->texture_rid);
}

void ViewportTexture::get_image_async(const Callable &p_callback) const {
	ERR_FAIL_COND_MSG(!p_callback.is_valid(), "get_image_async() needs a valid callback.");
	if (!vp) {
		_err_print_viewport_not_set();
		p_callback.call_deferred(Ref<Image>());
		return;
	}
	RS::get_singleton()->texture_2d_get_async(vp->texture_rid, p_callback);
}

void ViewportTexture::_err_print_viewport_not_set() const {
	if (!vp_pending && !vp_changed) {
		ERR_PRINT("Viewport Texture must be set to use it.");
	}
}

void ViewportTexture::_setup_local_to_scene(const Node *p_loc_scene) {
	// Always reset this, even if this call fails with an error.
	vp_pending = false;

	Node *vpn = p_loc_scene->get_node_or_null(path);
	ERR_FAIL_NULL_MSG(vpn, "Path to node is invalid: '" + String(path) + "'.");
	vp = Object::cast_to<Viewport>(vpn);
	ERR_FAIL_NULL_MSG(vp, "Path to node does not point to a viewport: '" + String(path) + "'.");

	vp->viewport_textures.insert(this);

	ERR_FAIL_NULL(RenderingServer::get_singleton());
	if (proxy_ph.is_valid()) {
		RS::get_singleton()->texture_proxy_update(proxy, vp->texture_rid);
		RS::get_singleton()->free_rid(proxy_ph);
		proxy_ph = RID();
	} else {
		ERR_FAIL_COND(proxy.is_valid()); // Should be invalid.
		proxy = RS::get_singleton()->texture_proxy_create(vp->texture_rid);
	}
	vp_changed = false;

	emit_changed();
}

void ViewportTexture::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_viewport_path_in_scene", "path"), &ViewportTexture::set_viewport_path_in_scene);
	ClassDB::bind_method(D_METHOD("get_viewport_path_in_scene"), &ViewportTexture::get_viewport_path_in_scene);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "viewport_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Viewport", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NODE_PATH_FROM_SCENE_ROOT), "set_viewport_path_in_scene", "get_viewport_path_in_scene");
}

ViewportTexture::ViewportTexture() {
	set_local_to_scene(true);
}

ViewportTexture::~ViewportTexture() {
	if (vp) {
		vp->viewport_textures.erase(this);
	}

	ERR_FAIL_NULL(RenderingServer::get_singleton());

	if (proxy_ph.is_valid()) {
		RS::get_singleton()->free_rid(proxy_ph);
	}
	if (proxy.is_valid()) {
		RS::get_singleton()->free_rid(proxy);
	}
}

void Viewport::_process_dirty_canvas_parent_orders() {
	for (const ObjectID &id : gui.canvas_parents_with_dirty_order) {
		Object *obj = ObjectDB::get_instance(id);
		if (!obj) {
			continue; // May have been deleted.
		}

		Node *n = static_cast<Node *>(obj);
		for (int i = 0; i < n->get_child_count(); i++) {
			Node *c = n->get_child(i);
			CanvasItem *ci = Object::cast_to<CanvasItem>(c);
			if (ci) {
				ci->update_draw_order();
				continue;
			}
			CanvasLayer *cl = Object::cast_to<CanvasLayer>(c);
			if (cl) {
				cl->update_draw_order();
			}
		}
	}

	gui.canvas_parents_with_dirty_order.clear();
}

void Viewport::_sub_window_update_order() {
	if (gui.sub_windows.size() < 2) {
		return;
	}

	// Reorder 'always on top' windows.
	int last_index = gui.sub_windows.size() - 1;
	for (int index = last_index, insert_index = last_index; index >= 0; index--) {
		SubWindow sw = gui.sub_windows[index];
		Window *parent_window = sw.window->get_parent_visible_window();
		bool parent_is_always_on_top = (parent_window != nullptr) && parent_window->get_flag(Window::FLAG_ALWAYS_ON_TOP);
		if (sw.window->get_flag(Window::FLAG_ALWAYS_ON_TOP) || (parent_is_always_on_top && sw.window->is_exclusive())) {
			if (index != insert_index) {
				gui.sub_windows.remove_at(index);
				gui.sub_windows.insert(insert_index, sw);
			}
			insert_index--;
		}
	}

	// Reorder exclusive children.
	for (int parent_index = 0; parent_index < gui.sub_windows.size(); parent_index++) {
		Window *exclusive_child = gui.sub_windows[parent_index].window->get_exclusive_child();
		if (exclusive_child != nullptr && exclusive_child->is_visible()) {
			int child_index = _sub_window_find(exclusive_child);
			if (child_index < parent_index) {
				SubWindow sw = gui.sub_windows[child_index];
				gui.sub_windows.remove_at(child_index);
				gui.sub_windows.insert(parent_index, sw);
			}
		}
	}

	for (int i = 0; i < gui.sub_windows.size(); i++) {
		RS::get_singleton()->canvas_item_set_draw_index(gui.sub_windows[i].canvas_item, i);
	}
}

void Viewport::_sub_window_register(Window *p_window) {
	ERR_FAIL_COND(!is_inside_tree());
	for (int i = 0; i < gui.sub_windows.size(); i++) {
		ERR_FAIL_COND(gui.sub_windows[i].window == p_window);
	}

	if (gui.sub_windows.is_empty()) {
		subwindow_canvas = RS::get_singleton()->canvas_create();
		RS::get_singleton()->viewport_attach_canvas(viewport, subwindow_canvas);
		RS::get_singleton()->viewport_set_canvas_stacking(viewport, subwindow_canvas, SUBWINDOW_CANVAS_LAYER, 0);
	}
	SubWindow sw;
	sw.canvas_item = RS::get_singleton()->canvas_item_create();
	RS::get_singleton()->canvas_item_set_parent(sw.canvas_item, subwindow_canvas);
	sw.window = p_window;
	gui.sub_windows.push_back(sw);

	if (gui.subwindow_drag == SUB_WINDOW_DRAG_DISABLED) {
		if (p_window->get_flag(Window::FLAG_NO_FOCUS)) {
			_sub_window_update_order();
		} else {
			_sub_window_grab_focus(p_window);
		}
	} else {
		int index = _sub_window_find(gui.currently_dragged_subwindow);
		sw = gui.sub_windows[index];
		gui.sub_windows.remove_at(index);
		gui.sub_windows.push_back(sw);
		_sub_window_update_order();
	}

	RenderingServer::get_singleton()->viewport_set_parent_viewport(p_window->viewport, viewport);
}

void Viewport::_sub_window_update(Window *p_window) {
	int index = _sub_window_find(p_window);

	// _sub_window_update is sometimes called deferred, and the window may have been closed since then.
	// For example, when the user resizes the game window.
	// In that case, _sub_window_find will not find it, which is expected.
	if (index == -1) {
		return;
	}

	SubWindow &sw = gui.sub_windows.write[index];
	sw.pending_window_update = false;

	RS::get_singleton()->canvas_item_clear(sw.canvas_item);
	const Rect2i r = Rect2i(p_window->get_position(), p_window->get_size());

	if (!p_window->get_flag(Window::FLAG_BORDERLESS)) {
		TextServer::set_current_drawn_item_oversampling(get_oversampling());

		Ref<StyleBox> panel = gui.subwindow_focused == p_window ? p_window->theme_cache.embedded_border : p_window->theme_cache.embedded_unfocused_border;
		panel->draw(sw.canvas_item, r);

		// Draw the title bar text.
		Ref<Font> title_font = p_window->theme_cache.title_font;
		int font_size = p_window->theme_cache.title_font_size;
		Color title_color = p_window->theme_cache.title_color;
		int title_height = p_window->theme_cache.title_height;
		int close_h_ofs = p_window->theme_cache.close_h_offset;
		int close_v_ofs = p_window->theme_cache.close_v_offset;

		const real_t title_space = r.size.width - panel->get_minimum_size().x - close_h_ofs;
		if (title_space > 0) {
			TextLine title_text = TextLine(p_window->get_displayed_title(), title_font, font_size);
			title_text.set_width(title_space);
			title_text.set_direction(p_window->is_layout_rtl() ? TextServer::DIRECTION_RTL : TextServer::DIRECTION_LTR);
			int x = (r.size.width - title_text.get_size().x) / 2;
			int y = (-title_height - title_text.get_size().y) / 2;

			Color font_outline_color = p_window->theme_cache.title_outline_modulate;
			int outline_size = p_window->theme_cache.title_outline_size;
			if (outline_size > 0 && font_outline_color.a > 0) {
				title_text.draw_outline(sw.canvas_item, r.position + Point2(x, y), outline_size, font_outline_color);
			}
			title_text.draw(sw.canvas_item, r.position + Point2(x, y), title_color);
		}

		bool pressed = gui.subwindow_focused == sw.window && gui.subwindow_drag == SUB_WINDOW_DRAG_CLOSE && gui.subwindow_drag_close_inside;
		Ref<Texture2D> close_icon = pressed ? p_window->theme_cache.close_pressed : p_window->theme_cache.close;
		close_icon->draw(sw.canvas_item, r.position + Vector2(r.size.width - close_h_ofs, -close_v_ofs));

		TextServer::set_current_drawn_item_oversampling(0.0);
	}

	const Transform2D xform = sw.window->window_transform * sw.window->stretch_transform;
	Rect2 vr = xform.xform(sw.window->get_visible_rect());
	vr.position += p_window->get_position();
	if (vr != r) {
		RS::get_singleton()->canvas_item_add_rect(sw.canvas_item, r, Color());
	}
	RS::get_singleton()->canvas_item_add_texture_rect(sw.canvas_item, vr, sw.window->get_texture()->get_rid());
}

void Viewport::_sub_window_grab_focus(Window *p_window) {
	if (p_window == nullptr) {
		// Release current focus.
		if (gui.subwindow_focused) {
			gui.subwindow_focused->_event_callback(DisplayServerEnums::WINDOW_EVENT_FOCUS_OUT);
			gui.subwindow_focused = nullptr;
			gui.subwindow_drag = SUB_WINDOW_DRAG_DISABLED;
		}

		Window *this_window = Object::cast_to<Window>(this);
		if (this_window) {
			this_window->_event_callback(DisplayServerEnums::WINDOW_EVENT_FOCUS_IN);
		}

		return;
	}

	// The index needs to be update before every usage in case an event callback changed the window list.
	int index = _sub_window_find(p_window);
	ERR_FAIL_COND(index == -1);

	if (p_window->get_flag(Window::FLAG_NO_FOCUS)) {
		// Release current focus.
		if (gui.subwindow_focused) {
			gui.subwindow_focused->_event_callback(DisplayServerEnums::WINDOW_EVENT_FOCUS_OUT);
			gui.subwindow_focused = nullptr;
			gui.subwindow_drag = SUB_WINDOW_DRAG_DISABLED;
		}
		// Can only move to foreground, but no focus granted.
		index = _sub_window_find(p_window);
		ERR_FAIL_COND(index == -1);
		SubWindow sw = gui.sub_windows[index];
		gui.sub_windows.remove_at(index);
		gui.sub_windows.push_back(sw);
		_sub_window_update_order();
		return;
	}

	if (gui.subwindow_focused) {
		if (gui.subwindow_focused == p_window) {
			return; // Nothing to do.
		}
		gui.subwindow_focused->_event_callback(DisplayServerEnums::WINDOW_EVENT_FOCUS_OUT);
		gui.subwindow_drag = SUB_WINDOW_DRAG_DISABLED;
	} else {
		Window *this_window = Object::cast_to<Window>(this);
		if (this_window) {
			this_window->_event_callback(DisplayServerEnums::WINDOW_EVENT_FOCUS_OUT);
		}
	}

	Window *old_focus = gui.subwindow_focused;

	gui.subwindow_focused = p_window;

	gui.subwindow_focused->_event_callback(DisplayServerEnums::WINDOW_EVENT_FOCUS_IN);

	{ // Move to foreground.
		index = _sub_window_find(p_window);
		ERR_FAIL_COND(index == -1);
		SubWindow sw = gui.sub_windows[index];
		gui.sub_windows.remove_at(index);
		gui.sub_windows.push_back(sw);
		index = gui.sub_windows.size() - 1;
		_sub_window_update_order();
	}

	if (old_focus) {
		_sub_window_update(old_focus);
	}

	_sub_window_update(p_window);
}

void Viewport::_sub_window_remove(Window *p_window) {
	int index = _sub_window_find(p_window);
	ERR_FAIL_COND(index == -1);

	ERR_FAIL_NULL(RenderingServer::get_singleton());

	SubWindow sw = gui.sub_windows[index];
	if (gui.subwindow_over == sw.window) {
		sw.window->_mouse_leave_viewport();
		gui.subwindow_over = nullptr;
	}
	RS::get_singleton()->free_rid(sw.canvas_item);
	gui.sub_windows.remove_at(index);

	if (gui.sub_windows.is_empty()) {
		RS::get_singleton()->free_rid(subwindow_canvas);
		subwindow_canvas = RID();
	}

	if (gui.currently_dragged_subwindow == p_window) {
		gui.subwindow_drag = SUB_WINDOW_DRAG_DISABLED;
		gui.currently_dragged_subwindow = nullptr;
	}

	if (gui.subwindow_focused == p_window) {
		Window *new_focused_window;
		Window *parent_visible = p_window->get_parent_visible_window();

		gui.subwindow_focused->_event_callback(DisplayServerEnums::WINDOW_EVENT_FOCUS_OUT);

		if (parent_visible) {
			new_focused_window = parent_visible;
		} else {
			new_focused_window = Object::cast_to<Window>(this);
		}

		if (new_focused_window) {
			int new_focused_index = _sub_window_find(new_focused_window);
			if (new_focused_index != -1) {
				gui.subwindow_focused = new_focused_window;
			} else {
				gui.subwindow_focused = nullptr;
			}

			new_focused_window->_event_callback(DisplayServerEnums::WINDOW_EVENT_FOCUS_IN);
		} else {
			gui.subwindow_focused = nullptr;
		}
	}

	RenderingServer::get_singleton()->viewport_set_parent_viewport(p_window->viewport, p_window->parent ? p_window->parent->viewport : RID());
}

int Viewport::_sub_window_find(Window *p_window) const {
	for (int i = 0; i < gui.sub_windows.size(); i++) {
		if (gui.sub_windows[i].window == p_window) {
			return i;
		}
	}

	return -1;
}

void Viewport::_update_viewport_path() {
	if (!is_inside_tree()) {
		return;
	}

	for (ViewportTexture *E : viewport_textures) {
		Node *loc_scene = E->get_local_scene();
		if (loc_scene && loc_scene->is_inside_tree()) {
			E->path = loc_scene->get_path_to(this);
		}
	}
}

bool Viewport::_can_hide_focus_state() {
	return Engine::get_singleton()->is_editor_hint() || GLOBAL_GET_CACHED(int, "gui/common/show_focus_state_on_pointer_event") < 2;
}

void Viewport::_on_settings_changed() {
	if (!gui.hide_focus || _can_hide_focus_state()) {
		return;
	}

	gui.hide_focus = false;
	// Show previously hidden focus.
	if (gui.key_focus) {
		gui.key_focus->queue_redraw();
	}
}

void Viewport::_notification(int p_what) {
	ERR_MAIN_THREAD_GUARD;

	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_update_viewport_path();

			if (get_parent()) {
				parent = get_parent()->get_viewport();
				RenderingServer::get_singleton()->viewport_set_parent_viewport(viewport, parent->get_viewport_rid());
			} else {
				parent = nullptr;
			}

			current_canvas = find_world_2d()->get_canvas();
			RenderingServer::get_singleton()->viewport_attach_canvas(viewport, current_canvas);
			RenderingServer::get_singleton()->viewport_set_canvas_transform(viewport, current_canvas, canvas_transform);
			RenderingServer::get_singleton()->viewport_set_canvas_cull_mask(viewport, canvas_cull_mask);
			_update_audio_listener_2d();
#ifndef _3D_DISABLED
			RenderingServer::get_singleton()->viewport_set_scenario(viewport, find_world_3d()->get_scenario());
			_update_audio_listener_3d();
#endif // _3D_DISABLED

			add_to_group("_viewports");
#ifndef PHYSICS_2D_DISABLED
			if (PhysicsServer2D::get_singleton()->debug_is_enabled()) {
				PhysicsServer2D::get_singleton()->space_set_debug_contacts(find_world_2d()->get_space(), get_tree()->get_collision_debug_contact_count());
				contact_2d_debug = RenderingServer::get_singleton()->canvas_item_create();
				RenderingServer::get_singleton()->canvas_item_set_parent(contact_2d_debug, current_canvas);
				set_physics_process_internal(true);
			}
#endif // PHYSICS_2D_DISABLED
#ifndef PHYSICS_3D_DISABLED
			if (PhysicsServer3D::get_singleton()->debug_is_enabled()) {
				PhysicsServer3D::get_singleton()->space_set_debug_contacts(find_world_3d()->get_space(), get_tree()->get_collision_debug_contact_count());
				contact_3d_debug_multimesh = RenderingServer::get_singleton()->multimesh_create();
				RenderingServer::get_singleton()->multimesh_allocate_data(contact_3d_debug_multimesh, get_tree()->get_collision_debug_contact_count(), RSE::MULTIMESH_TRANSFORM_3D, false);
				RenderingServer::get_singleton()->multimesh_set_visible_instances(contact_3d_debug_multimesh, 0);
				RenderingServer::get_singleton()->multimesh_set_mesh(contact_3d_debug_multimesh, get_tree()->get_debug_contact_mesh()->get_rid());
				contact_3d_debug_instance = RenderingServer::get_singleton()->instance_create();
				RenderingServer::get_singleton()->instance_set_base(contact_3d_debug_instance, contact_3d_debug_multimesh);
				RenderingServer::get_singleton()->instance_set_scenario(contact_3d_debug_instance, find_world_3d()->get_scenario());
				RenderingServer::get_singleton()->instance_geometry_set_flag(contact_3d_debug_instance, RSE::INSTANCE_FLAG_DRAW_NEXT_FRAME_IF_VISIBLE, true);
				set_physics_process_internal(true);
			}
#endif // PHYSICS_3D_DISABLED
			_update_texture_filter_changed(false);
			_update_texture_repeat_changed(false);

#ifndef _3D_DISABLED
			if (scaling_3d_dynamic && scaling_3d_dynamic_remember) {
				_scaling_3d_dynamic_load_remembered();
			}
#endif // _3D_DISABLED
		} break;

		case NOTIFICATION_READY: {
#ifndef _3D_DISABLED
			if (audio_listener_3d_set.size() && !audio_listener_3d) {
				AudioListener3D *first = nullptr;
				for (AudioListener3D *E : audio_listener_3d_set) {
					if (first == nullptr || first->is_greater_than(E)) {
						first = E;
					}
				}

				if (first) {
					first->make_current();
				}
			}

			if (camera_3d_set.size() && !camera_3d) {
				// There are cameras but no current camera, pick first in tree and make it current.
				Camera3D *first = nullptr;
				for (Camera3D *E : camera_3d_set) {
					if (first == nullptr || first->is_greater_than(E)) {
						first = E;
					}
				}

				if (first) {
					first->make_current();
				}
			}
#endif // _3D_DISABLED
		} break;

		case NOTIFICATION_EXIT_TREE: {
			_gui_cancel_tooltip();

			RenderingServer::get_singleton()->viewport_set_scenario(viewport, RID());
			RenderingServer::get_singleton()->viewport_remove_canvas(viewport, current_canvas);
#ifndef PHYSICS_2D_DISABLED
			if (contact_2d_debug.is_valid()) {
				RenderingServer::get_singleton()->free_rid(contact_2d_debug);
				contact_2d_debug = RID();
			}
#endif // PHYSICS_2D_DISABLED

#ifndef PHYSICS_3D_DISABLED
			if (contact_3d_debug_multimesh.is_valid()) {
				RenderingServer::get_singleton()->free_rid(contact_3d_debug_multimesh);
				RenderingServer::get_singleton()->free_rid(contact_3d_debug_instance);
				contact_3d_debug_instance = RID();
				contact_3d_debug_multimesh = RID();
			}
#endif // PHYSICS_3D_DISABLED

			remove_from_group("_viewports");
			set_physics_process_internal(false);

			RS::get_singleton()->viewport_set_active(viewport, false);
			RenderingServer::get_singleton()->viewport_set_parent_viewport(viewport, RID());
		} break;

		case NOTIFICATION_PATH_RENAMED: {
			_update_viewport_path();
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			// Note: internal process should only be enabled if use_xr or scaling_3d_dynamic is true,
			// but we check anyway to be future proof.
			// This is currently a polling approach.
#ifndef XR_DISABLED
			if (use_xr) {
				_check_xr_size();
			}
#endif // XR_DISABLED
#ifndef _3D_DISABLED
			if (scaling_3d_dynamic) {
				_scaling_3d_dynamic_poll();
			}
#endif // _3D_DISABLED
		} break;

#if !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)
		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			if (!get_tree()) {
				return;
			}

#ifndef PHYSICS_2D_DISABLED
			if (PhysicsServer2D::get_singleton()->debug_is_enabled() && contact_2d_debug.is_valid()) {
				RenderingServer::get_singleton()->canvas_item_clear(contact_2d_debug);
				RenderingServer::get_singleton()->canvas_item_set_draw_index(contact_2d_debug, 0xFFFFF); //very high index

				Vector<Vector2> points = PhysicsServer2D::get_singleton()->space_get_contacts(find_world_2d()->get_space());
				int point_count = PhysicsServer2D::get_singleton()->space_get_contact_count(find_world_2d()->get_space());
				Color ccol = get_tree()->get_debug_collision_contact_color();

				for (int i = 0; i < point_count; i++) {
					RenderingServer::get_singleton()->canvas_item_add_rect(contact_2d_debug, Rect2(points[i] - Vector2(2, 2), Vector2(5, 5)), ccol);
				}
			}
#endif // PHYSICS_2D_DISABLED
#ifndef PHYSICS_3D_DISABLED
			if (PhysicsServer3D::get_singleton()->debug_is_enabled() && contact_3d_debug_multimesh.is_valid()) {
				Vector<Vector3> points = PhysicsServer3D::get_singleton()->space_get_contacts(find_world_3d()->get_space());
				int point_count = PhysicsServer3D::get_singleton()->space_get_contact_count(find_world_3d()->get_space());

				RS::get_singleton()->multimesh_set_visible_instances(contact_3d_debug_multimesh, point_count);

				for (int i = 0; i < point_count; i++) {
					Transform3D point_transform;
					point_transform.origin = points[i];
					RS::get_singleton()->multimesh_instance_set_transform(contact_3d_debug_multimesh, i, point_transform);
				}
			}
#endif // PHYSICS_3D_DISABLED
		} break;
#endif // !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)

		case NOTIFICATION_VP_MOUSE_ENTER: {
			gui.mouse_in_viewport = true;
		} break;

		case NOTIFICATION_VP_MOUSE_EXIT: {
			gui.mouse_in_viewport = false;
			_drop_physics_mouseover();
			// When the mouse exits the viewport, we don't want to end
			// mouse_focus, because, for example, we want to continue
			// dragging a scrollbar even if the mouse has left the viewport.
		} break;

		case NOTIFICATION_WM_WINDOW_FOCUS_OUT: {
			_gui_cancel_tooltip();
			_drop_physics_mouseover();
			_drop_mouse_focus();
			// When the window focus changes, we want to end mouse_focus, but
			// not the mouse_over. Note: The OS will trigger a separate mouse
			// exit event if the change in focus results in the mouse exiting
			// the window.
		} break;

		case NOTIFICATION_PREDELETE: {
			if (gui_parent) {
				gui_parent->gui.tooltip_popup = nullptr;
				gui_parent->gui.tooltip_label = nullptr;
			}
		} break;
	}
}

#if !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)
void Viewport::_process_picking() {
	if (!is_inside_tree()) {
		return;
	}
	if (!physics_object_picking) {
		return;
	}
	if (Object::cast_to<Window>(this) && Input::get_singleton()->get_mouse_mode() == Input::MouseMode::MOUSE_MODE_CAPTURED) {
		return;
	}
	if (!gui.mouse_in_viewport || gui.subwindow_over) {
		// Clear picking events if the mouse has left the viewport or is over an embedded window.
		// These are locations, that are expected to not trigger physics picking.
		physics_picking_events.clear();
		return;
	}
#ifndef XR_DISABLED
	if (use_xr) {
		if (XRServer::get_singleton() != nullptr) {
			Ref<XRInterface> xr_interface = XRServer::get_singleton()->get_primary_interface();
			if (xr_interface.is_valid() && xr_interface->is_initialized() && xr_interface->get_view_count() > 1) {
				WARN_PRINT_ONCE("Object picking can't be used when stereo rendering, this will be turned off!");
				physics_object_picking = false; // don't try again.
				return;
			}
		}
	}
#endif // XR_DISABLED

	_drop_physics_mouseover(true);

#ifndef PHYSICS_3D_DISABLED
	Vector2 last_pos(1e20, 1e20);
	CollisionObject3D *last_object = nullptr;
	ObjectID last_id;
	PS3DT::RayResult result;
#endif // PHYSICS_3D_DISABLED

#ifndef PHYSICS_2D_DISABLED
	PhysicsDirectSpaceState2D *ss2d = PhysicsServer2D::get_singleton()->space_get_direct_state(find_world_2d()->get_space());
#endif // PHYSICS_2D_DISABLED

	SubViewportContainer *parent_svc = Object::cast_to<SubViewportContainer>(get_parent());
	bool parent_ignore_mouse = (parent_svc && parent_svc->get_mouse_filter_with_override() == Control::MOUSE_FILTER_IGNORE);
	bool create_passive_hover_event = true;
	if (gui.mouse_over.is_valid() || parent_ignore_mouse) {
		// When the mouse is over a Control node, passive hovering would cause input events for Colliders, that are behind Control nodes.
		// When parent SubViewportContainer ignores mouse, that setting should be respected.
		create_passive_hover_event = false;
	} else {
		for (const Ref<InputEvent> &e : physics_picking_events) {
			Ref<InputEventMouse> m = e;
			if (m.is_valid()) {
				// A mouse event exists, so passive hovering isn't necessary.
				create_passive_hover_event = false;
				break;
			}
		}
	}

	if (create_passive_hover_event) {
		// Create a mouse motion event. This is necessary because objects or camera may have moved.
		// While this extra event is sent, it is checked if both camera and last object and last ID did not move.
		// If nothing changed, the event is discarded to avoid flooding with unnecessary motion events every frame.
		Ref<InputEventMouseMotion> mm;
		mm.instantiate();

		mm->set_device(InputEvent::DEVICE_ID_INTERNAL);
		mm->set_position(get_mouse_position());
		mm->set_global_position(mm->get_position());
		mm->set_alt_pressed(Input::get_singleton()->is_key_pressed(Key::ALT));
		mm->set_shift_pressed(Input::get_singleton()->is_key_pressed(Key::SHIFT));
		mm->set_ctrl_pressed(Input::get_singleton()->is_key_pressed(Key::CTRL));
		mm->set_meta_pressed(Input::get_singleton()->is_key_pressed(Key::META));
		mm->set_button_mask(Input::get_singleton()->get_mouse_button_mask());
		physics_picking_events.push_back(mm);
	}

	while (physics_picking_events.size()) {
		local_input_handled = false;
		if (!handle_input_locally) {
			Viewport *vp = this;
			while (!Object::cast_to<Window>(vp) && vp->get_parent()) {
				vp = vp->get_parent()->get_viewport();
			}
			vp->local_input_handled = false;
		}

		Ref<InputEvent> ev = physics_picking_events.front()->get();
		physics_picking_events.pop_front();

		Vector2 pos;
		bool is_mouse = false;

		Ref<InputEventMouseMotion> mm = ev;

		if (mm.is_valid()) {
			pos = mm->get_position();
			is_mouse = true;
		}

		Ref<InputEventMouseButton> mb = ev;

		if (mb.is_valid()) {
			pos = mb->get_position();
			is_mouse = true;
		}

		Ref<InputEventScreenDrag> sd = ev;

		if (sd.is_valid()) {
			pos = sd->get_position();
		}

		Ref<InputEventScreenTouch> st = ev;

		if (st.is_valid()) {
			pos = st->get_position();
		}

		// Avoid unused variable warning if 2D and 3D are both disabled.
		(void)is_mouse;
#ifndef PHYSICS_2D_DISABLED
		if (ss2d) {
			// Send to 2D.

			uint64_t frame = get_tree()->get_frame();

			PS2DT::ShapeResult res[64];
			for (const CanvasLayer *E : canvas_layers) {
				Transform2D canvas_layer_transform;
				ObjectID canvas_layer_id;
				if (E) {
					// A descendant CanvasLayer.
					canvas_layer_transform = E->get_final_transform();
					canvas_layer_id = E->get_instance_id();
				} else {
					// This Viewport's builtin canvas.
					canvas_layer_transform = get_canvas_transform();
					canvas_layer_id = ObjectID();
				}

				Vector2 point = canvas_layer_transform.affine_inverse().xform(pos);

				PS2DT::PointParameters point_params;
				point_params.position = point;
				point_params.canvas_instance_id = canvas_layer_id;
				point_params.collide_with_areas = true;
				point_params.pick_point = true;

				int rc = ss2d->intersect_point(point_params, res, 64);
				if (physics_object_picking_sort) {
					struct ComparatorCollisionObjects {
						bool operator()(const PS2DT::ShapeResult &p_a, const PS2DT::ShapeResult &p_b) const {
							if (!p_a.collider_id.is_valid() || !p_b.collider_id.is_valid()) {
								return false;
							}
							CollisionObject2D *a = ObjectDB::get_instance<CollisionObject2D>(p_a.collider_id);
							CollisionObject2D *b = ObjectDB::get_instance<CollisionObject2D>(p_b.collider_id);
							if (!a || !b) {
								return false;
							}
							int za = a->get_effective_z_index();
							int zb = b->get_effective_z_index();
							if (za != zb) {
								return zb < za;
							}
							return a->is_greater_than(b);
						}
					};
					SortArray<PS2DT::ShapeResult, ComparatorCollisionObjects> sorter;
					sorter.sort(res, rc);
				}
				for (int i = 0; i < rc; i++) {
					if (is_input_handled()) {
						break;
					}
					if (res[i].collider_id.is_valid()) {
						CollisionObject2D *co = ObjectDB::get_instance<CollisionObject2D>(res[i].collider_id);
						if (co && co->can_process()) {
							bool send_event = true;
							if (is_mouse) {
								HashMap<ObjectID, uint64_t>::Iterator F = physics_2d_mouseover.find(res[i].collider_id);
								if (!F) {
									physics_2d_mouseover.insert(res[i].collider_id, frame);
									co->_mouse_enter();
								} else {
									F->value = frame;
									// It was already hovered, so don't send the event if it's faked.
									if (mm.is_valid() && mm->get_device() == InputEvent::DEVICE_ID_INTERNAL) {
										send_event = false;
									}
								}
								HashMap<Pair<ObjectID, int>, uint64_t>::Iterator SF = physics_2d_shape_mouseover.find(Pair(res[i].collider_id, res[i].shape));
								if (!SF) {
									physics_2d_shape_mouseover.insert(Pair(res[i].collider_id, res[i].shape), frame);
									co->_mouse_shape_enter(res[i].shape);
								} else {
									SF->value = frame;
								}
							}

							if (send_event) {
								co->_input_event_call(this, ev, res[i].shape);
							}

							if (physics_object_picking_first_only) {
								break;
							}
						}
					}
				}
			}

			if (is_mouse) {
				_cleanup_mouseover_colliders(false, false, frame);
			}
		}
#endif // PHYSICS_2D_DISABLED

#ifndef PHYSICS_3D_DISABLED
		if (physics_object_picking_first_only && is_input_handled()) {
			continue;
		}

		CollisionObject3D *capture_object = nullptr;
		if (physics_object_capture.is_valid()) {
			capture_object = ObjectDB::get_instance<CollisionObject3D>(physics_object_capture);
			if (!capture_object || !capture_object->is_inside_tree() || !camera_3d || (mb.is_valid() && mb->get_button_index() == MouseButton::LEFT && !mb->is_pressed())) {
				physics_object_capture = ObjectID();
			} else {
				last_id = physics_object_capture;
				last_object = capture_object;
			}
		}

		if (pos == last_pos) {
			if (last_id.is_valid()) {
				CollisionObject3D *current_last_object = ObjectDB::get_instance<CollisionObject3D>(last_id);
				if (current_last_object && current_last_object == last_object && current_last_object->is_inside_tree()) {
					_collision_object_3d_input_event(current_last_object, camera_3d, ev, result.position, result.normal, result.shape);
					if (current_last_object->get_capture_input_on_drag() && mb.is_valid() && mb->get_button_index() == MouseButton::LEFT && mb->is_pressed()) {
						physics_object_capture = last_id;
					}
				} else {
					last_id = ObjectID();
					last_object = nullptr;
				}
			}
		} else {
			if (camera_3d) {
				Vector3 from = camera_3d->project_ray_origin(pos);
				Vector3 dir = camera_3d->project_ray_normal(pos);
				real_t depth_far = camera_3d->get_far();

				PhysicsDirectSpaceState3D *space = PhysicsServer3D::get_singleton()->space_get_direct_state(find_world_3d()->get_space());
				if (space) {
					PS3DT::RayParameters ray_params;
					ray_params.from = from;
					ray_params.to = from + dir * depth_far;
					ray_params.collide_with_areas = true;
					ray_params.pick_ray = true;

					bool col = space->intersect_ray(ray_params, result);
					ObjectID new_collider;
					CollisionObject3D *co = col && result.collider_id.is_valid() ? ObjectDB::get_instance<CollisionObject3D>(result.collider_id) : nullptr;
					if (co && co->can_process()) {
						new_collider = result.collider_id;
						if (!capture_object) {
							last_object = co;
							last_id = result.collider_id;
							if (co->get_capture_input_on_drag() && mb.is_valid() && mb->get_button_index() == MouseButton::LEFT && mb->is_pressed()) {
								physics_object_capture = last_id;
							}
						}
					}

					if (is_mouse && new_collider != physics_object_over) {
						if (physics_object_over.is_valid()) {
							CollisionObject3D *previous_co = ObjectDB::get_instance<CollisionObject3D>(physics_object_over);
							if (previous_co && previous_co->is_inside_tree()) {
								previous_co->_mouse_exit();
							}
						}

						if (new_collider.is_valid()) {
							DEV_ASSERT(co);
							co->_mouse_enter();
						}

						physics_object_over = new_collider;
					}
					if (capture_object) {
						_collision_object_3d_input_event(capture_object, camera_3d, ev, result.position, result.normal, result.shape);
					} else if (new_collider.is_valid()) {
						_collision_object_3d_input_event(co, camera_3d, ev, result.position, result.normal, result.shape);
					}
				}

				last_pos = pos;
			}
		}
#endif // PHYSICS_3D_DISABLED
	}
}
#endif // !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)

RID Viewport::get_viewport_rid() const {
	ERR_READ_THREAD_GUARD_V(RID());
	return viewport;
}

void Viewport::update_canvas_items() {
	ERR_MAIN_THREAD_GUARD;
	if (!is_inside_tree()) {
		return;
	}

	if (is_embedding_subwindows()) {
		for (Viewport::SubWindow w : gui.sub_windows) {
			if (w.window && !w.pending_window_update) {
				w.pending_window_update = true;
				w.window->_update_viewport_size();
				callable_mp(this, &Viewport::_sub_window_update).call_deferred(w.window);
			}
		}
	}
	_update_canvas_items(this);
}

void Viewport::set_use_oversampling(bool p_oversampling) {
	ERR_MAIN_THREAD_GUARD;
	if (use_font_oversampling == p_oversampling) {
		return;
	}
	use_font_oversampling = p_oversampling;
	_set_size(_get_size(), _get_view_count(), _get_size_2d_override(), _is_size_allocated());
}

bool Viewport::is_using_oversampling() const {
	ERR_READ_THREAD_GUARD_V(false);
	return use_font_oversampling;
}

void Viewport::set_oversampling_override(float p_oversampling) {
	ERR_MAIN_THREAD_GUARD;
	if (font_oversampling_override == p_oversampling) {
		return;
	}
	font_oversampling_override = p_oversampling;
	_set_size(_get_size(), _get_view_count(), _get_size_2d_override(), _is_size_allocated());
}

float Viewport::get_oversampling_override() const {
	ERR_READ_THREAD_GUARD_V(0.0);
	return font_oversampling_override;
}

bool Viewport::_set_size(const Size2i &p_size, const int p_view_count, const Size2 &p_size_2d_override, bool p_allocated) {
	Transform2D stretch_transform_new = Transform2D();
	float new_font_oversampling = 1.0;
	if (is_size_2d_override_stretch_enabled() && p_size_2d_override.width > 0 && p_size_2d_override.height > 0) {
		Size2 scale = Size2(p_size) / p_size_2d_override;
		stretch_transform_new.scale(scale);

		if (use_font_oversampling) {
			if (font_oversampling_override <= 0.0) {
				new_font_oversampling = MAX(scale.x, scale.y);
			} else {
				new_font_oversampling = font_oversampling_override;
			}
		} else {
			new_font_oversampling = 1.0;
		}
	} else if (use_font_oversampling && font_oversampling_override > 0.0) {
		new_font_oversampling = font_oversampling_override;
	}

	Size2i new_size = p_size.maxi(2);
	if (size == new_size && view_count == p_view_count && size_allocated == p_allocated && stretch_transform == stretch_transform_new && p_size_2d_override == size_2d_override && new_font_oversampling == font_oversampling) {
		return false;
	}

	if (new_font_oversampling != font_oversampling) {
		TS->reference_oversampling_level(new_font_oversampling);
		TS->unreference_oversampling_level(font_oversampling);

		DPITexture::reference_scaling_level(new_font_oversampling);
		DPITexture::unreference_scaling_level(font_oversampling);
	}

	size = new_size;
	view_count = p_view_count;
	size_allocated = p_allocated;
	size_2d_override = p_size_2d_override;
	stretch_transform = stretch_transform_new;
	font_oversampling = new_font_oversampling;

	if (p_allocated) {
		RS::get_singleton()->viewport_set_size(viewport, size.width, size.height, view_count);
	} else {
		RS::get_singleton()->viewport_set_size(viewport, 0, 0, 0);
	}

	_update_global_transform();
	update_configuration_warnings();

	update_canvas_items();

	for (ViewportTexture *E : viewport_textures) {
		E->emit_changed();
	}

	emit_signal(SNAME("size_changed"));

	Rect2i limit = get_visible_rect();
	for (int i = 0; i < gui.sub_windows.size(); ++i) {
		Window *sw = gui.sub_windows[i].window;
#ifdef TOOLS_ENABLED
		if (!is_part_of_edited_scene() && sw->is_part_of_edited_scene()) {
			continue;
		}
#endif
		if (!sw->is_clamped_to_embedder()) {
			continue;
		}
		Rect2i rect = Rect2i(sw->position, sw->size);
		Rect2i new_rect = sw->fit_rect_in_parent(rect, limit);
		if (new_rect != rect) {
			sw->set_position(new_rect.position);
			sw->set_size(new_rect.size);
		}
	}
	return true;
}

void Viewport::_check_xr_size() {
#ifndef XR_DISABLED
	// If our viewport has the use_xr flag set, our size and layout is managed by the XRServer.
	if (use_xr && XRServer::get_singleton() != nullptr) {
		Ref<XRInterface> xr_interface = XRServer::get_singleton()->get_primary_interface();
		if (xr_interface.is_valid() && xr_interface->is_initialized()) {
			Size2 xr_size = xr_interface->get_render_target_size();
			int xr_view_count = xr_interface->get_view_count();

			_set_size((Size2i)xr_size, xr_view_count, Size2i(0, 0), true);
		} else {
			// Set to default and prevent rendering for now (unless in editor, so we get a preview).
			bool is_editor = Engine::get_singleton()->is_editor_hint();
			_set_size(is_editor ? Size2i(512, 512) : Size2i(0, 0), is_editor ? 1 : 0, Size2i(0, 0), false);
		}
	}
#endif // XR_DISABLED
}

Size2i Viewport::_get_size() const {
	return size;
}

Size2 Viewport::_get_size_2d_override() const {
	return size_2d_override;
}

int Viewport::_get_view_count() const {
	return view_count;
}

bool Viewport::_is_size_allocated() const {
	return size_allocated;
}

Rect2 Viewport::get_visible_rect() const {
	ERR_READ_THREAD_GUARD_V(Rect2());
	Rect2 r;

	if (size == Size2()) {
		r = Rect2(Point2(), DisplayServer::get_singleton()->window_get_size());
	} else {
		r = Rect2(Point2(), size);
	}

	if (size_2d_override != Size2()) {
		r.size = size_2d_override;
	}

	return r;
}

void Viewport::canvas_parent_mark_dirty(Node *p_node) {
	ERR_MAIN_THREAD_GUARD;
	bool request_update = gui.canvas_parents_with_dirty_order.is_empty();
	gui.canvas_parents_with_dirty_order.insert(p_node->get_instance_id());
	if (request_update) {
		callable_mp(this, &Viewport::_process_dirty_canvas_parent_orders).call_deferred();
	}
}

void Viewport::set_canvas_transform(const Transform2D &p_transform) {
	ERR_MAIN_THREAD_GUARD;
	canvas_transform = p_transform;

	RenderingServer::get_singleton()->viewport_set_canvas_transform(viewport, find_world_2d()->get_canvas(), canvas_transform);
}

Transform2D Viewport::get_canvas_transform() const {
	ERR_READ_THREAD_GUARD_V(Transform2D());
	return canvas_transform;
}

void Viewport::_update_global_transform() {
	Transform2D sxform = stretch_transform * global_canvas_transform;

	RenderingServer::get_singleton()->viewport_set_global_canvas_transform(viewport, sxform);
}

void Viewport::set_global_canvas_transform(const Transform2D &p_transform) {
	ERR_MAIN_THREAD_GUARD;
	global_canvas_transform = p_transform;

	_update_global_transform();
}

Transform2D Viewport::get_global_canvas_transform() const {
	ERR_READ_THREAD_GUARD_V(Transform2D());
	return global_canvas_transform;
}

void Viewport::_canvas_layer_add(CanvasLayer *p_canvas_layer) {
	canvas_layers.insert(p_canvas_layer);
}

void Viewport::_canvas_layer_remove(CanvasLayer *p_canvas_layer) {
	canvas_layers.erase(p_canvas_layer);
}

void Viewport::set_transparent_background(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	transparent_bg = p_enable;
	RS::get_singleton()->viewport_set_transparent_background(viewport, p_enable);
}

bool Viewport::has_transparent_background() const {
	ERR_READ_THREAD_GUARD_V(false);
	return transparent_bg;
}

void Viewport::set_use_hdr_2d(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	use_hdr_2d = p_enable;
	RS::get_singleton()->viewport_set_use_hdr_2d(viewport, p_enable);
}

bool Viewport::is_using_hdr_2d() const {
	ERR_READ_THREAD_GUARD_V(false);
	return use_hdr_2d;
}

void Viewport::set_world_2d(const Ref<World2D> &p_world_2d) {
	ERR_MAIN_THREAD_GUARD;
	if (world_2d == p_world_2d) {
		return;
	}

	if (is_inside_tree()) {
		RenderingServer::get_singleton()->viewport_remove_canvas(viewport, current_canvas);
	}

	if (world_2d.is_valid()) {
		world_2d->remove_viewport(this);
	}

	if (p_world_2d.is_valid()) {
		bool do_propagate = world_2d.is_valid() && is_inside_tree();
		world_2d = p_world_2d;
		if (do_propagate) {
			_propagate_world_2d_changed(this);
		}
	} else {
		WARN_PRINT("Invalid world_2d");
		world_2d.instantiate();
	}

	world_2d->register_viewport(this);
	_update_audio_listener_2d();

	if (is_inside_tree()) {
		current_canvas = find_world_2d()->get_canvas();
		RenderingServer::get_singleton()->viewport_attach_canvas(viewport, current_canvas);
	}
}

Ref<World2D> Viewport::find_world_2d() const {
	ERR_READ_THREAD_GUARD_V(Ref<World2D>());
	if (world_2d.is_valid()) {
		return world_2d;
	} else if (parent) {
		return parent->find_world_2d();
	} else {
		return Ref<World2D>();
	}
}

void Viewport::_propagate_drag_notification(Node *p_node, int p_what) {
	// Send notification to p_node and all children and descendant nodes of p_node, except to SubViewports which are not children of a SubViewportContainer.
	p_node->notification(p_what);
	bool is_svc = Object::cast_to<SubViewportContainer>(p_node);
	for (int i = 0; i < p_node->get_child_count(); i++) {
		Node *c = p_node->get_child(i);
		if (!is_svc && Object::cast_to<SubViewport>(c)) {
			continue;
		}
		Viewport::_propagate_drag_notification(c, p_what);
	}
}

Ref<World2D> Viewport::get_world_2d() const {
	ERR_READ_THREAD_GUARD_V(Ref<World2D>());
	return world_2d;
}

Transform2D Viewport::get_stretch_transform() const {
	return stretch_transform;
}

Transform2D Viewport::get_final_transform() const {
	ERR_READ_THREAD_GUARD_V(Transform2D());
	return stretch_transform * global_canvas_transform;
}

void Viewport::_update_canvas_items(Node *p_node) {
	if (p_node != this) {
		Window *w = Object::cast_to<Window>(p_node);
		if (w && (!w->is_inside_tree() || !w->is_embedded())) {
			return;
		}

		CanvasItem *ci = Object::cast_to<CanvasItem>(p_node);
		if (ci) {
			ci->queue_redraw();
		}
	}

	int cc = p_node->get_child_count();

	for (int i = 0; i < cc; i++) {
		_update_canvas_items(p_node->get_child(i));
	}
}

Ref<ViewportTexture> Viewport::get_texture() const {
	ERR_READ_THREAD_GUARD_V(Ref<ViewportTexture>());
	return default_texture;
}

void Viewport::set_positional_shadow_atlas_size(int p_size) {
	ERR_MAIN_THREAD_GUARD;
	positional_shadow_atlas_size = p_size;
	RS::get_singleton()->viewport_set_positional_shadow_atlas_size(viewport, p_size, positional_shadow_atlas_16_bits);
}

int Viewport::get_positional_shadow_atlas_size() const {
	ERR_READ_THREAD_GUARD_V(0);
	return positional_shadow_atlas_size;
}

void Viewport::set_positional_shadow_atlas_16_bits(bool p_16_bits) {
	ERR_MAIN_THREAD_GUARD;
	if (positional_shadow_atlas_16_bits == p_16_bits) {
		return;
	}

	positional_shadow_atlas_16_bits = p_16_bits;
	RS::get_singleton()->viewport_set_positional_shadow_atlas_size(viewport, positional_shadow_atlas_size, positional_shadow_atlas_16_bits);
}

bool Viewport::get_positional_shadow_atlas_16_bits() const {
	ERR_READ_THREAD_GUARD_V(false);
	return positional_shadow_atlas_16_bits;
}
void Viewport::set_positional_shadow_atlas_quadrant_subdiv(int p_quadrant, PositionalShadowAtlasQuadrantSubdiv p_subdiv) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_quadrant, 4);
	ERR_FAIL_INDEX(p_subdiv, SHADOW_ATLAS_QUADRANT_SUBDIV_MAX);

	if (positional_shadow_atlas_quadrant_subdiv[p_quadrant] == p_subdiv) {
		return;
	}

	positional_shadow_atlas_quadrant_subdiv[p_quadrant] = p_subdiv;
	static const int subdiv[SHADOW_ATLAS_QUADRANT_SUBDIV_MAX] = { 0, 1, 4, 16, 64, 256, 1024 };

	RS::get_singleton()->viewport_set_positional_shadow_atlas_quadrant_subdivision(viewport, p_quadrant, subdiv[p_subdiv]);
}

Viewport::PositionalShadowAtlasQuadrantSubdiv Viewport::get_positional_shadow_atlas_quadrant_subdiv(int p_quadrant) const {
	ERR_READ_THREAD_GUARD_V(SHADOW_ATLAS_QUADRANT_SUBDIV_DISABLED);
	ERR_FAIL_INDEX_V(p_quadrant, 4, SHADOW_ATLAS_QUADRANT_SUBDIV_DISABLED);
	return positional_shadow_atlas_quadrant_subdiv[p_quadrant];
}

Ref<InputEvent> Viewport::_make_input_local(const Ref<InputEvent> &ev) {
	if (ev.is_null()) {
		return ev; // No transformation defined for null event
	}

	Transform2D ai = get_final_transform().affine_inverse();
	Ref<InputEventMouse> me = ev;
	if (me.is_valid()) {
		me = me->xformed_by(ai);
		// For InputEventMouse, the global position is not adjusted by ev->xformed_by() and needs to be set separately.
		me->set_global_position(me->get_position());
		return me;
	}
	return ev->xformed_by(ai);
}

Vector2 Viewport::get_mouse_position() const {
	ERR_READ_THREAD_GUARD_V(Vector2());
	if (get_section_root_viewport() != SceneTree::get_singleton()->get_root()) {
		// Rely on the most recent mouse coordinate from an InputEventMouse in push_input.
		// In this case get_screen_transform is not applicable, because it is ambiguous.
		return gui.last_mouse_pos;
	} else if (DisplayServer::get_singleton()->has_feature(DisplayServerEnums::FEATURE_MOUSE) && !DisplayServer::get_singleton()->has_feature(DisplayServerEnums::FEATURE_EMBEDDED)) {
		Transform2D xform = get_screen_transform_internal(true);
		if (xform.determinant() == 0) {
			// Screen transform can be non-invertible when the Window is minimized.
			return Vector2();
		}
		return xform.affine_inverse().xform(DisplayServer::get_singleton()->mouse_get_position());
	} else {
		// Fallback to Input for getting mouse position in case of emulated mouse.
		return get_screen_transform_internal().affine_inverse().xform(Input::get_singleton()->get_mouse_position());
	}
}

void Viewport::warp_mouse(const Vector2 &p_position) {
	ERR_MAIN_THREAD_GUARD;
	Transform2D xform = get_screen_transform_internal();
	Vector2 gpos = xform.xform(p_position);
	Input::get_singleton()->warp_mouse(gpos);
}

Point2 Viewport::wrap_mouse_in_rect(const Vector2 &p_relative, const Rect2 &p_rect) {
	// Move the mouse cursor from its current position to a location bounded by `p_rect`
	// in accordance with a heuristic that takes the traveled distance `p_relative` of the mouse
	// into account.

	// All parameters are in viewport coordinates.
	// p_relative denotes the distance to the previous mouse position.
	// p_rect denotes the area, in which the mouse should be confined in.

	// The relative distance reported for the next event after a warp is in the boundaries of the
	// size of the rect on that axis, but it may be greater, in which case there's no problem as
	// fmod() will warp it, but if the pointer has moved in the opposite direction between the
	// pointer relocation and the subsequent event, the reported relative distance will be less
	// than the size of the rect and thus fmod() will be disabled for handling the situation.
	// And due to this mouse warping mechanism being stateless, we need to apply some heuristics
	// to detect the warp: if the relative distance is greater than the half of the size of the
	// relevant rect (checked per each axis), it will be considered as the consequence of a former
	// pointer warp.

	const Point2 rel_sign(p_relative.x >= 0.0f ? 1 : -1, p_relative.y >= 0.0 ? 1 : -1);
	const Size2 warp_margin = p_rect.size * 0.5f;
	const Point2 rel_warped(
			Math::fmod(p_relative.x + rel_sign.x * warp_margin.x, p_rect.size.x) - rel_sign.x * warp_margin.x,
			Math::fmod(p_relative.y + rel_sign.y * warp_margin.y, p_rect.size.y) - rel_sign.y * warp_margin.y);

	const Point2 pos_local = get_mouse_position() - p_rect.position;
	const Point2 pos_warped(Math::fposmod(pos_local.x, p_rect.size.x), Math::fposmod(pos_local.y, p_rect.size.y));
	if (pos_warped != pos_local) {
		warp_mouse(pos_warped + p_rect.position);
	}

	return rel_warped;
}

void Viewport::_gui_sort_roots() {
	if (!gui.roots_order_dirty) {
		return;
	}

	gui.roots.sort_custom<Control::CComparator>();

	gui.roots_order_dirty = false;
}

void Viewport::_gui_cancel_tooltip() {
	gui.tooltip_control = nullptr;
	pointer2d.tooltip_node = ObjectID();
	gui.tooltip_text = "";

	if (gui.tooltip_timer.is_valid()) {
		gui.tooltip_timer->release_connections();
		gui.tooltip_timer = Ref<SceneTreeTimer>();
	}
	if (gui.tooltip_popup) {
		gui.tooltip_popup->queue_free();
	}
}

String Viewport::_gui_get_tooltip(Control *p_control, const Vector2 &p_pos, Control **r_tooltip_owner) {
	Vector2 pos = p_pos;
	String tooltip;

	while (p_control) {
		tooltip = p_control->get_tooltip(pos);

		if (r_tooltip_owner) {
			*r_tooltip_owner = p_control;
		}

		// If we found a tooltip, we stop here.
		if (!tooltip.is_empty()) {
			break;
		}

		// Otherwise, we check parent controls unless some conditions prevent it.

		if (p_control->get_mouse_filter_with_override() == Control::MOUSE_FILTER_STOP) {
			break;
		}
		if (p_control->is_set_as_top_level()) {
			break;
		}

		// Transform cursor pos for parent control.
		pos = p_control->get_transform().xform(pos);

		p_control = p_control->get_parent_control();
	}

	return tooltip;
}

void Viewport::cancel_tooltip() {
	_gui_cancel_tooltip();
}

void Viewport::show_tooltip(Control *p_control) {
	if (!p_control) {
		return;
	}

	if (gui.tooltip_timer.is_valid()) {
		gui.tooltip_timer->release_connections();
		gui.tooltip_timer = Ref<SceneTreeTimer>();
	}
	gui.tooltip_control = p_control;
	_gui_show_tooltip_at(p_control->get_size() / 2);
}

void Viewport::_gui_show_tooltip() {
	_gui_show_tooltip_at(gui.last_mouse_pos);
}

void Viewport::_gui_show_tooltip_at(const Point2i &p_pos) {
	if (!gui.tooltip_control) {
		return;
	}

	// Get the Control under cursor and the relevant tooltip text, if any.
	Control *tooltip_owner = nullptr;
	gui.tooltip_text = _gui_get_tooltip(
			gui.tooltip_control,
			gui.tooltip_control->get_global_transform_with_canvas().affine_inverse().xform(gui.last_mouse_pos),
			&tooltip_owner);
	gui.tooltip_text = gui.tooltip_text.strip_edges();

	// Controls can implement `make_custom_tooltip` to provide their own tooltip.
	// This should be a Control node which will be added as child to a TooltipPanel.
	Control *base_tooltip = tooltip_owner->make_custom_tooltip(gui.tooltip_text);

	// When the custom control is not visible, don't show any tooltip.
	// This way, the custom tooltip from `ConnectionsDockTree` can create
	// its own tooltip without conflicting with the default one, even an empty tooltip.
	if (base_tooltip && !base_tooltip->is_visible()) {
		memdelete(base_tooltip);
		return;
	}

	if (gui.tooltip_text.is_empty() && !base_tooltip) {
		return; // Nothing to show.
	}

	// Remove previous popup if we change something.
	if (gui.tooltip_popup) {
		memdelete(gui.tooltip_popup);
		gui.tooltip_popup = nullptr;
	}

	if (!tooltip_owner) {
		return;
	}
	_gui_popup_tooltip(tooltip_owner, base_tooltip, tooltip_owner->get_tooltip_auto_translate_mode_at(tooltip_owner->get_global_transform_with_canvas().affine_inverse().xform(gui.last_mouse_pos)));
}

void Viewport::_gui_popup_tooltip(Node *p_owner, Control *p_custom, Node::AutoTranslateMode p_auto_translate_mode) {
	Control *base_tooltip = p_custom;

	// Popup window which houses the tooltip content.
	PopupPanel *panel = memnew(PopupPanel);
	panel->set_theme_type_variation(SNAME("TooltipPanel"));

	// If no custom tooltip is given, use a default implementation.
	if (!base_tooltip) {
		gui.tooltip_label = memnew(Label);
		gui.tooltip_label->set_theme_type_variation(SNAME("TooltipLabel"));
		gui.tooltip_label->set_text(gui.tooltip_text);
		gui.tooltip_label->set_auto_translate_mode(p_auto_translate_mode);
		base_tooltip = gui.tooltip_label;
		panel->connect(SceneStringName(mouse_entered), callable_mp(this, &Viewport::_gui_cancel_tooltip));
	}

	base_tooltip->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);

	panel->set_flag(Window::FLAG_NO_FOCUS, true);
	panel->set_flag(Window::FLAG_POPUP, false);
	panel->set_flag(Window::FLAG_MOUSE_PASSTHROUGH, true);
	panel->set_wrap_controls(true);
	panel->set_default_canvas_item_texture_filter(get_default_canvas_item_texture_filter());
	panel->set_default_canvas_item_texture_repeat(get_default_canvas_item_texture_repeat());
	panel->add_child(base_tooltip);
	panel->gui_parent = this;

	gui.tooltip_popup = panel;

	p_owner->add_child(gui.tooltip_popup);

	Window *window = Object::cast_to<Window>(gui.tooltip_popup->get_embedder());
	if (!window) { // Not embedded.
		window = gui.tooltip_popup->get_parent_visible_window();
	}
	Size2 scale = get_popup_base_transform().get_scale();
	real_t popup_scale = MIN(scale.x, scale.y);
	Point2 tooltip_offset = GLOBAL_GET_CACHED(Point2, "display/mouse_cursor/tooltip_position_offset");
	tooltip_offset *= popup_scale;
	Rect2 r(gui.tooltip_pos + tooltip_offset, gui.tooltip_popup->get_contents_minimum_size());
	Rect2i vr;
	if (gui.tooltip_popup->is_embedded()) {
		vr = gui.tooltip_popup->get_embedder()->get_visible_rect();
	} else {
		vr = window->get_usable_parent_rect();
	}
	panel->content_scale_factor = popup_scale;
	r.size *= popup_scale;
	r.size = r.size.ceil();
	r.size = r.size.min(panel->get_max_size());

	if (!DisplayServer::get_singleton()->has_feature(DisplayServerEnums::FEATURE_SELF_FITTING_WINDOWS) || gui.tooltip_popup->is_embedded()) {
		if (r.size.x + r.position.x > vr.size.x + vr.position.x) {
			// Place it in the opposite direction. If it fails, just hug the border.
			r.position.x = gui.tooltip_pos.x - r.size.x - tooltip_offset.x;

			if (r.position.x < vr.position.x) {
				r.position.x = vr.position.x + vr.size.x - r.size.x;
			}
		} else if (r.position.x < vr.position.x) {
			r.position.x = vr.position.x;
		}

		if (r.size.y + r.position.y > vr.size.y + vr.position.y) {
			// Same as above.
			r.position.y = gui.tooltip_pos.y - r.size.y - tooltip_offset.y;

			if (r.position.y < vr.position.y) {
				r.position.y = vr.position.y + vr.size.y - r.size.y;
			}
		} else if (r.position.y < vr.position.y) {
			r.position.y = vr.position.y;
		}
	}

	DisplayServerEnums::WindowID active_popup = DisplayServer::get_singleton()->window_get_active_popup();
	if (active_popup == DisplayServerEnums::INVALID_WINDOW_ID || active_popup == window->get_window_id()) {
		gui.tooltip_popup->popup(r);
	}
	gui.tooltip_popup->child_controls_changed();
}

void Viewport::_gui_call_input(Control *p_control, const Ref<InputEvent> &p_input) {
	Ref<InputEvent> ev = p_input;

	// Returns true if an event should be impacted by a control's mouse filter.
	bool is_pointer_event = Ref<InputEventMouse>(p_input).is_valid() || Ref<InputEventScreenDrag>(p_input).is_valid() || Ref<InputEventScreenTouch>(p_input).is_valid();

	Ref<InputEventMouseButton> mb = p_input;
	bool is_scroll_event = mb.is_valid() &&
			(mb->get_button_index() == MouseButton::WHEEL_DOWN ||
					mb->get_button_index() == MouseButton::WHEEL_UP ||
					mb->get_button_index() == MouseButton::WHEEL_LEFT ||
					mb->get_button_index() == MouseButton::WHEEL_RIGHT);

	CanvasItem *ci = p_control;
	while (ci) {
		Control *control = Object::cast_to<Control>(ci);
		if (control) {
			if (control->get_mouse_filter_with_override() != Control::MOUSE_FILTER_IGNORE) {
				control->_call_gui_input(ev);
			}

			if (!control->is_inside_tree() || control->is_set_as_top_level()) {
				break;
			}
			if (control->get_mouse_filter_with_override() == Control::MOUSE_FILTER_STOP && is_pointer_event && !(is_scroll_event && control->data.force_pass_scroll_events)) {
				// Mouse, ScreenDrag and ScreenTouch events are stopped by default with MOUSE_FILTER_STOP, unless we have a scroll event and force_pass_scroll_events set to true
				set_input_as_handled();
				break;
			}
		}

		if (is_input_handled()) {
			// Break when the event is set to handled in a child Control node or after physics picking in SubViewport.
			break;
		}

		if (ci->is_set_as_top_level()) {
			break;
		}

		ev = ev->xformed_by(ci->get_transform()); // Transform event upwards.
		ci = ci->get_parent_item();
	}
}

void Viewport::_gui_call_notification(Control *p_control, int p_what) {
	CanvasItem *ci = p_control;
	while (ci) {
		Control *control = Object::cast_to<Control>(ci);
		if (control) {
			if (control->get_mouse_filter_with_override() != Control::MOUSE_FILTER_IGNORE) {
				control->notification(p_what);
			}

			if (!control->is_inside_tree()) {
				break;
			}

			if (!control->is_inside_tree() || control->is_set_as_top_level()) {
				break;
			}
			if (control->get_mouse_filter_with_override() == Control::MOUSE_FILTER_STOP) {
				break;
			}
		}

		if (ci->is_set_as_top_level()) {
			break;
		}

		ci = ci->get_parent_item();
	}
}

// `gui_find_control` doesn't take embedded windows into account. So the caller of this function
// needs to make sure, that there is no embedded window at the specified position.
Control *Viewport::gui_find_control(const Point2 &p_global) {
	ERR_MAIN_THREAD_GUARD_V(nullptr);

	_gui_sort_roots();

	// The editor's own UI always follows z_index; a project chooses (new projects do).
	if (Engine::get_singleton()->is_editor_hint() || GLOBAL_GET_CACHED(bool, "gui/common/input_follows_z_index")) {
		return _gui_find_control_by_z(p_global);
	}

	for (List<Control *>::Element *E = gui.roots.back(); E; E = E->prev()) {
		Control *sw = E->get();
		if (!sw->is_visible_in_tree()) {
			continue;
		}

		Transform2D xform;
		CanvasItem *pci = sw->get_parent_item();
		if (pci) {
			xform = pci->get_global_transform_with_canvas();
		} else {
			xform = sw->get_canvas_transform();
		}

		Control *ret = _gui_find_control_at_pos(sw, p_global, xform);
		if (ret) {
			return ret;
		}
	}

	return nullptr;
}

// Clicks that follow z_index (gui/common/input_follows_z_index).
//
// The roots are walked as before, but a walk skips the canvas items listed as raised (a z_index of their own, inside a
// tree of Controls: a Control or, say, a Node2D between Controls). Each raised item is then searched as a subtree of its
// own, and of every hit the one drawn on top wins, by the
// same rule as the renderer's (canvas_item_draws_above()). Within one walk z_index cannot change, so a walk still stops at
// its first hit, and a UI with no raised Controls costs what it did.

void Viewport::_gui_add_z_raised(CanvasItem *p_item) {
	gui.z_raised.push_back(p_item);
}

void Viewport::_gui_remove_z_raised(CanvasItem *p_item) {
	const int64_t index = gui.z_raised.find(p_item);
	if (index >= 0) {
		gui.z_raised.remove_at_unordered(index);
	}
}

static Transform2D _gui_parent_xform(const CanvasItem *p_item) {
	const CanvasItem *parent = p_item->get_parent_item();
	return parent ? parent->get_global_transform_with_canvas() : p_item->get_canvas_transform();
}

// Whether the pointer can reach a raised item through its ancestors: all visible, and inside every ancestor that clips its
// contents, up to the first one that is top level or a root.
bool Viewport::_gui_z_raised_reachable(CanvasItem *p_item, const Point2 &p_global, Transform2D &r_xform) const {
	if (!p_item->is_visible_in_tree()) {
		return false;
	}
	r_xform = _gui_parent_xform(p_item);
	if (p_item->is_set_as_top_level()) {
		return true;
	}
	for (CanvasItem *ci = p_item->get_parent_item(); ci; ci = ci->get_parent_item()) {
		Control *c = Object::cast_to<Control>(ci);
		if (c && c->is_clipping_contents()) {
			const Transform2D xform = c->get_global_transform_with_canvas();
			if (xform.determinant() == 0.0f || !c->has_point(xform.affine_inverse().xform(p_global))) {
				return false;
			}
		}
		if (ci->is_set_as_top_level() || (c && c->data.RI)) {
			break;
		}
	}
	return true;
}

static bool _gui_may_draw_above(const CanvasItem *p_item, const Control *p_best) {
	// Everything a walk from p_item can return is in its canvas layer at its effective z: only a higher layer, or a higher
	// or equal z in the same layer, can be drawn over p_best.
	const int layer = p_item->get_canvas_layer();
	const int best_layer = p_best->get_canvas_layer();
	if (layer != best_layer) {
		return layer > best_layer;
	}
	return p_item->get_effective_z_index() >= p_best->get_effective_z_index();
}

Control *Viewport::_gui_find_control_by_z(const Point2 &p_global) {
	Control *best = nullptr;
	for (List<Control *>::Element *E = gui.roots.back(); E; E = E->prev()) {
		Control *root = E->get();
		if (!root->is_visible_in_tree()) {
			continue;
		}
		// Roots are sorted by layer, then tree order: with an equal layer and z, the one found first is drawn on top.
		if (best && (!_gui_may_draw_above(root, best) || (root->get_canvas_layer() == best->get_canvas_layer() && root->get_effective_z_index() == best->get_effective_z_index()))) {
			continue;
		}
		Control *hit = _gui_find_control_at_pos(root, p_global, _gui_parent_xform(root), true);
		if (hit && (!best || Viewport::canvas_item_draws_above(hit, best))) {
			best = hit;
		}
	}

	Control *drag_preview = _gui_get_drag_preview();
	for (CanvasItem *raised : gui.z_raised) {
		const Control *raised_control = Object::cast_to<Control>(raised);
		if (raised_control && raised_control->data.RI) {
			continue; // A root: walked above.
		}
		if (best && !_gui_may_draw_above(raised, best)) {
			continue;
		}
		if (drag_preview && (raised == drag_preview || drag_preview->is_ancestor_of(raised))) {
			continue;
		}
		Transform2D xform;
		if (!_gui_z_raised_reachable(raised, p_global, xform)) {
			continue;
		}
		Control *hit = _gui_find_control_at_pos(raised, p_global, xform, true);
		if (hit && (!best || Viewport::canvas_item_draws_above(hit, best))) {
			best = hit;
		}
	}
	return best;
}

Control *Viewport::_gui_find_control_at_pos(CanvasItem *p_node, const Point2 &p_global, const Transform2D &p_xform, bool p_by_z) {
	if (!p_node->is_visible()) {
		return nullptr; // Canvas item hidden, discard.
	}

	Transform2D matrix = p_xform * p_node->get_transform();
	// matrix.determinant() == 0.0f implies that node does not exist on scene
	if (matrix.determinant() == 0.0f) {
		return nullptr;
	}

	Control *c = Object::cast_to<Control>(p_node);

	if (!c || !c->is_clipping_contents() || c->has_point(matrix.affine_inverse().xform(p_global))) {
		for (int i = p_node->get_child_count() - 1; i >= 0; i--) {
			CanvasItem *ci = Object::cast_to<CanvasItem>(p_node->get_child(i));
			if (!ci || ci->is_set_as_top_level()) {
				continue;
			}
			if (p_by_z && ci->gui_z_raised_viewport) {
				continue; // Raised by its own z_index: searched on its own.
			}

			Control *ret = _gui_find_control_at_pos(ci, p_global, matrix, p_by_z);
			if (ret) {
				return ret;
			}
		}
	}

	if (!c || c->get_mouse_filter_with_override() == Control::MOUSE_FILTER_IGNORE) {
		return nullptr;
	}

	matrix.affine_invert();
	if (!c->has_point(matrix.xform(p_global))) {
		return nullptr;
	}

	Control *drag_preview = _gui_get_drag_preview();
	if (!drag_preview || (c != drag_preview && !drag_preview->is_ancestor_of(c))) {
		return c;
	}

	return nullptr;
}

// Node2D pointer input (Node2D::pointer_filter).
//
// Node2Ds that opt in are hit-tested against their layout rectangle (or the script's _pointer_has_point()) and share one
// hit order with the GUI: the topmost Node2D and the Control under the pointer are compared by draw order, and only the
// one on top gets the event. This runs just before the GUI, after _input().

bool Viewport::canvas_item_draws_above(const CanvasItem *p_a, const CanvasItem *p_b) {
	ERR_FAIL_NULL_V(p_a, false);
	ERR_FAIL_NULL_V(p_b, false);
	if (p_a == p_b) {
		return false;
	}
	const int layer_a = p_a->get_canvas_layer();
	const int layer_b = p_b->get_canvas_layer();
	if (layer_a != layer_b) {
		return layer_a > layer_b;
	}
	const int z_a = p_a->get_effective_z_index();
	const int z_b = p_b->get_effective_z_index();
	if (z_a != z_b) {
		return z_a > z_b;
	}

	// Same layer and z: the tree decides, as the renderer draws it (children over parents unless drawn behind them,
	// later siblings over earlier ones, y-sorted siblings by their position).
	LocalVector<const Node *> path_a;
	LocalVector<const Node *> path_b;
	for (const Node *n = p_a; n; n = n->get_parent()) {
		path_a.push_back(n);
	}
	for (const Node *n = p_b; n; n = n->get_parent()) {
		path_b.push_back(n);
	}
	int64_t ia = int64_t(path_a.size()) - 1;
	int64_t ib = int64_t(path_b.size()) - 1;
	if (path_a[ia] != path_b[ib]) {
		return false; // Not in the same tree.
	}
	while (ia > 0 && ib > 0 && path_a[ia - 1] == path_b[ib - 1]) {
		ia--;
		ib--;
	}
	if (ia == 0) {
		// p_a is an ancestor of p_b.
		const CanvasItem *child = Object::cast_to<CanvasItem>(path_b[ib - 1]);
		return child && child->is_draw_behind_parent_enabled();
	}
	if (ib == 0) {
		// p_b is an ancestor of p_a.
		const CanvasItem *child = Object::cast_to<CanvasItem>(path_a[ia - 1]);
		return !(child && child->is_draw_behind_parent_enabled());
	}

	const Node *branch_a = path_a[ia - 1];
	const Node *branch_b = path_b[ib - 1];
	const CanvasItem *item_a = Object::cast_to<CanvasItem>(branch_a);
	const CanvasItem *item_b = Object::cast_to<CanvasItem>(branch_b);
	const CanvasItem *parent = Object::cast_to<CanvasItem>(path_a[ia]);
	if (item_a && item_b) {
		const bool behind_a = item_a->is_draw_behind_parent_enabled();
		const bool behind_b = item_b->is_draw_behind_parent_enabled();
		if (behind_a != behind_b) {
			return behind_b;
		}
		if (parent && parent->is_y_sort_enabled()) {
			// Children of y-sorted children are sorted with them: compare the deepest item reached through y-sorted nodes.
			const Transform2D to_parent = parent->get_global_transform().affine_inverse();
			const auto sort_y = [&](const LocalVector<const Node *> &p_path, int64_t p_branch) -> real_t {
				const CanvasItem *item = Object::cast_to<CanvasItem>(p_path[p_branch]);
				for (int64_t i = p_branch; i > 0; i--) {
					const CanvasItem *current = Object::cast_to<CanvasItem>(p_path[i]);
					const CanvasItem *next = Object::cast_to<CanvasItem>(p_path[i - 1]);
					if (!current || !next || !current->is_y_sort_enabled()) {
						break;
					}
					item = next;
				}
				return (to_parent * item->get_global_transform()).get_origin().y;
			};
			const real_t y_a = sort_y(path_a, ia - 1);
			const real_t y_b = sort_y(path_b, ib - 1);
			if (y_a != y_b) {
				return y_a > y_b;
			}
		}
	}
	return branch_a->get_index() > branch_b->get_index();
}

void Viewport::_pointer2d_add_target(Node2D *p_node) {
	const uint32_t slot = pointer2d.targets.size();
	Pointer2D::Target t;
	t.node = p_node;
	t.changed_at = pointer2d.event_serial;
	t.loose_pos = pointer2d.loose.size();
	pointer2d.targets.push_back(t);
	pointer2d.loose.push_back(slot);
	p_node->pointer_target_slot = slot;
}

void Viewport::_pointer2d_loose_remove(uint32_t p_slot) {
	Pointer2D::Target &t = pointer2d.targets[p_slot];
	const uint32_t pos = t.loose_pos;
	const uint32_t last = pointer2d.loose[pointer2d.loose.size() - 1];
	pointer2d.loose[pos] = last;
	pointer2d.targets[last].loose_pos = pos;
	pointer2d.loose.resize(pointer2d.loose.size() - 1);
	t.loose = false;
}

void Viewport::_pointer2d_unindex(uint32_t p_slot) {
	Pointer2D::Target &t = pointer2d.targets[p_slot];
	if (t.loose) {
		return;
	}
	Pointer2D::CanvasIndex **found = pointer2d.canvases.getptr(t.canvas);
	if (found) {
		Pointer2D::CanvasIndex *index = *found;
		index->bvh.remove(t.leaf);
		index->count--;
		if (index->count == 0) {
			memdelete(index);
			pointer2d.canvases.erase(t.canvas);
		} else if (index->any == t.node) {
			index->any = nullptr;
			for (const Pointer2D::Target &other : pointer2d.targets) {
				if (!other.loose && other.node != t.node && other.canvas == t.canvas) {
					index->any = other.node;
					break;
				}
			}
		}
	}
	t.leaf = DynamicBVH::ID();
	t.loose = true;
	t.loose_pos = pointer2d.loose.size();
	pointer2d.loose.push_back(p_slot);
}

bool Viewport::_pointer2d_index(uint32_t p_slot) {
	Pointer2D::Target &t = pointer2d.targets[p_slot];
	Node2D *node = t.node;
	if (!node->is_inside_tree() || !node->_pointer_hits_within_layout_rect()) {
		return false;
	}
	Rect2 bounds = node->get_global_transform().xform(node->get_layout_rect());
	bounds = bounds.grow(1); // Float slack: the exact test decides.
	const RID canvas = node->get_canvas();
	Pointer2D::CanvasIndex **found = pointer2d.canvases.getptr(canvas);
	Pointer2D::CanvasIndex *index = found ? *found : nullptr;
	if (!index) {
		index = memnew(Pointer2D::CanvasIndex);
		pointer2d.canvases.insert(canvas, index);
	}
	_pointer2d_loose_remove(p_slot);
	t.canvas = canvas;
	t.leaf = index->bvh.insert(AABB(Vector3(bounds.position.x, bounds.position.y, 0), Vector3(bounds.size.x, bounds.size.y, 0)), node);
	index->count++;
	if (!index->any) {
		index->any = node;
	}
	return true;
}

void Viewport::_pointer2d_target_changed(uint32_t p_slot) {
	ERR_FAIL_UNSIGNED_INDEX(p_slot, pointer2d.targets.size());
	pointer2d.targets[p_slot].changed_at = pointer2d.event_serial;
	_pointer2d_unindex(p_slot);
}

void Viewport::_pointer2d_clear_capture_for(const ObjectID &p_id) {
	LocalVector<int> released;
	for (const KeyValue<int, ObjectID> &kv : pointer2d.capture) {
		if (kv.value == p_id) {
			released.push_back(kv.key);
		}
	}
	for (int pointer : released) {
		pointer2d.capture.erase(pointer);
	}
}

void Viewport::_pointer2d_remove_target(Node2D *p_node) {
	const uint32_t slot = p_node->pointer_target_slot;
	ERR_FAIL_COND(slot >= pointer2d.targets.size() || pointer2d.targets[slot].node != p_node);
	_pointer2d_unindex(slot);
	_pointer2d_loose_remove(slot);
	const uint32_t last = pointer2d.targets.size() - 1;
	if (slot != last) {
		pointer2d.targets[slot] = pointer2d.targets[last];
		Pointer2D::Target &moved = pointer2d.targets[slot];
		moved.node->pointer_target_slot = slot;
		if (moved.loose) {
			pointer2d.loose[moved.loose_pos] = slot;
		}
	}
	pointer2d.targets.resize(last);
	const ObjectID id = p_node->get_instance_id();
	_pointer2d_clear_capture_for(id);
	const int64_t hovered = pointer2d.hover_hierarchy.find(id);
	if (hovered >= 0) {
		pointer2d.hover_hierarchy.remove_at(hovered);
		if (!pointer2d.sending_hover_signals) {
			pointer2d.sending_hover_signals = true;
			p_node->emit_signal(SNAME("pointer_exited"));
			pointer2d.sending_hover_signals = false;
		}
	}
}

bool Viewport::_pointer2d_target_hit(Node2D *p_node, const Point2 &p_pos) const {
	if (!p_node->is_visible_in_tree()) {
		return false;
	}
	const Transform2D xform = p_node->get_global_transform_with_canvas();
	if (xform.determinant() == 0.0f) {
		return false;
	}
	if (!p_node->pointer_has_point(xform.affine_inverse().xform(p_pos))) {
		return false;
	}
	// A Control that clips its contents clips the Node2Ds inside it too.
	for (CanvasItem *ci = p_node; ci && !ci->is_set_as_top_level();) {
		ci = ci->get_parent_item();
		Control *c = Object::cast_to<Control>(ci);
		if (c && c->is_clipping_contents()) {
			const Transform2D cx = c->get_global_transform_with_canvas();
			if (cx.determinant() == 0.0f || !c->has_point(cx.affine_inverse().xform(p_pos))) {
				return false;
			}
		}
	}
	return true;
}

Node2D *Viewport::_pointer2d_find_target(const Point2 &p_pos) {
	Node2D *best = nullptr;
	auto consider = [&](Node2D *p_node) {
		if (p_node->is_inside_tree() && _pointer2d_target_hit(p_node, p_pos) && (!best || canvas_item_draws_above(p_node, best))) {
			best = p_node;
		}
	};
	// By index, re-read each time: a script's _pointer_has_point() may add, remove or move targets.
	if (pointer2d.targets.size() < Pointer2D::INDEX_MIN_TARGETS) {
		for (uint32_t i = 0; i < pointer2d.targets.size(); i++) {
			consider(pointer2d.targets[i].node);
		}
		return best;
	}

	// Targets that have kept still go into their canvas's tree.
	for (int64_t i = (int64_t)pointer2d.loose.size() - 1; i >= 0; i--) {
		const uint32_t slot = pointer2d.loose[i];
		if (pointer2d.event_serial - pointer2d.targets[slot].changed_at >= Pointer2D::INDEX_QUIET_EVENTS) {
			_pointer2d_index(slot); // Swaps a later, already visited, entry into place i.
		}
	}
	// The tree hits are gathered before any is tested, as testing may change the trees.
	LocalVector<ObjectID> indexed;
	struct Collect {
		LocalVector<ObjectID> *out;
		bool operator()(void *p_data) {
			out->push_back(static_cast<Node2D *>(p_data)->get_instance_id());
			return false; // Keep going.
		}
	} collect{ &indexed };
	for (const KeyValue<RID, Pointer2D::CanvasIndex *> &E : pointer2d.canvases) {
		Node2D *any = E.value->any;
		if (!any || !any->is_inside_tree()) {
			continue;
		}
		const Transform2D canvas_xform = any->get_canvas_transform();
		if (canvas_xform.determinant() == 0.0f) {
			continue;
		}
		const Point2 p = canvas_xform.affine_inverse().xform(p_pos);
		E.value->bvh.aabb_query(AABB(Vector3(p.x, p.y, 0), Vector3()), collect);
	}
	for (uint32_t i = 0; i < pointer2d.loose.size(); i++) {
		consider(pointer2d.targets[pointer2d.loose[i]].node);
	}
	for (const ObjectID &id : indexed) {
		Node2D *node = ObjectDB::get_instance<Node2D>(id);
		if (node) {
			consider(node);
		}
	}
	return best;
}

Node2D *Viewport::_pointer2d_resolve(const Point2 &p_pos, Control *&r_control) {
	r_control = gui_find_control(p_pos);
	if (pointer2d.targets.is_empty()) {
		return nullptr;
	}
	Node2D *node = _pointer2d_find_target(p_pos);
	if (!node || (r_control && canvas_item_draws_above(r_control, node))) {
		return nullptr;
	}
	r_control = nullptr;
	return node;
}

Node2D *Viewport::pointer_find_node_2d(const Point2 &p_global) {
	ERR_MAIN_THREAD_GUARD_V(nullptr);
	Control *control = nullptr;
	return _pointer2d_resolve(p_global, control);
}

void Viewport::_pointer2d_set_hover(Node2D *p_node) {
	if (pointer2d.sending_hover_signals) {
		return; // A handler changed something; the next pointer event updates the hover again.
	}
	// The hit node and the ancestors that get the same events (see _pointer2d_call_input()).
	LocalVector<ObjectID> hierarchy;
	for (CanvasItem *ci = p_node; ci;) {
		Node2D *node = Object::cast_to<Node2D>(ci);
		if (node && node->get_pointer_filter() != Control::MOUSE_FILTER_IGNORE) {
			hierarchy.push_back(node->get_instance_id());
			if (node->get_pointer_filter() == Control::MOUSE_FILTER_STOP) {
				break;
			}
		}
		if (ci->is_set_as_top_level()) {
			break;
		}
		ci = ci->get_parent_item();
		if (Object::cast_to<Control>(ci)) {
			break; // Controls are the GUI's.
		}
	}
	bool same = hierarchy.size() == pointer2d.hover_hierarchy.size();
	for (uint32_t i = 0; same && i < hierarchy.size(); i++) {
		same = hierarchy[i] == pointer2d.hover_hierarchy[i];
	}
	if (same) {
		return;
	}

	LocalVector<ObjectID> old_hierarchy(pointer2d.hover_hierarchy);
	pointer2d.hover_hierarchy = hierarchy;
	if (pointer2d.tooltip_node.is_valid() && !hierarchy.has(pointer2d.tooltip_node)) {
		_gui_cancel_tooltip();
	}
	pointer2d.sending_hover_signals = true;
	// Exits from the innermost node out, then enters from the outermost node in.
	for (const ObjectID &id : old_hierarchy) {
		if (!hierarchy.has(id)) {
			Node2D *node = ObjectDB::get_instance<Node2D>(id);
			if (node && node->is_inside_tree()) {
				node->emit_signal(SNAME("pointer_exited"));
			}
		}
	}
	for (int64_t i = int64_t(hierarchy.size()) - 1; i >= 0; i--) {
		if (!old_hierarchy.has(hierarchy[i])) {
			Node2D *node = ObjectDB::get_instance<Node2D>(hierarchy[i]);
			if (node && node->is_inside_tree()) {
				node->emit_signal(SNAME("pointer_entered"));
			}
		}
	}
	pointer2d.sending_hover_signals = false;
}

void Viewport::_pointer2d_call_input(Node2D *p_node, const Ref<InputEvent> &p_event) {
	Ref<InputEvent> ev = p_event->xformed_by(p_node->get_global_transform_with_canvas().affine_inverse());
	CanvasItem *ci = p_node;
	while (ci) {
		Node2D *node = Object::cast_to<Node2D>(ci);
		if (node && node->get_pointer_filter() != Control::MOUSE_FILTER_IGNORE) {
			if (node->can_process()) {
				node->_call_pointer_input(ev);
			}
			if (!node->is_inside_tree()) {
				break;
			}
			if (node->get_pointer_filter() == Control::MOUSE_FILTER_STOP) {
				set_input_as_handled();
				break;
			}
		}
		if (is_input_handled() || ci->is_set_as_top_level()) {
			break;
		}
		ev = ev->xformed_by(ci->get_transform()); // Into the parent's space.
		ci = ci->get_parent_item();
		if (Object::cast_to<Control>(ci)) {
			break; // Controls are the GUI's.
		}
	}
}

void Viewport::_pointer2d_set_drag_preview(Node2D *p_node, Control *p_control) {
	ERR_FAIL_NULL(p_control);
	ERR_FAIL_COND(p_control->is_inside_tree());
	ERR_FAIL_COND(p_control->get_parent() != nullptr);
	Control *drag_preview = _gui_get_drag_preview();
	if (drag_preview) {
		memdelete(drag_preview);
	}
	p_control->set_as_top_level(true);
	p_control->set_position(gui.last_mouse_pos);
	p_node->add_child(p_control);
	p_control->set_z_index(RSE::CANVAS_ITEM_Z_MAX);
	gui.drag_preview_id = p_control->get_instance_id();
}

bool Viewport::_pointer2d_try_drag(Node2D *p_node) {
	// The pressed node, then the ancestors that get its events, as Controls try their parents.
	Viewport *section_root = get_section_root_viewport();
	CanvasItem *ci = p_node;
	while (ci) {
		Node2D *node = Object::cast_to<Node2D>(ci);
		if (node && node->get_pointer_filter() != Control::MOUSE_FILTER_IGNORE) {
			section_root->gui.global_dragging = true;
			const Point2 local = node->get_global_transform_with_canvas().affine_inverse().xform(pointer2d.drag_press_pos);
			section_root->gui.drag_data = node->get_drag_data(local);
			if (section_root->gui.drag_data.get_type() != Variant::NIL) {
				gui.dragging = true;
				pointer2d.capture.erase(-1);
				Viewport::_propagate_drag_notification(section_root, NOTIFICATION_DRAG_BEGIN);
				return true;
			}
			Control *drag_preview = _gui_get_drag_preview();
			if (drag_preview) {
				ERR_PRINT("Don't set a drag preview and return null data. Preview was deleted and drag request ignored.");
				memdelete(drag_preview);
				gui.drag_preview_id = ObjectID();
			}
			section_root->gui.global_dragging = false;
			if (node->get_pointer_filter() == Control::MOUSE_FILTER_STOP) {
				break;
			}
		}
		if (ci->is_set_as_top_level()) {
			break;
		}
		ci = ci->get_parent_item();
		if (Object::cast_to<Control>(ci)) {
			break;
		}
	}
	return false;
}

void Viewport::_pointer2d_update_drop(Node2D *p_node, const Point2 &p_pos) {
	pointer2d.drop_node = ObjectID();
	Viewport *section_root = get_section_root_viewport();
	if (!p_node || !section_root->gui.global_dragging) {
		return;
	}
	for (CanvasItem *ci = p_node; ci;) {
		Node2D *node = Object::cast_to<Node2D>(ci);
		if (node && node->get_pointer_filter() != Control::MOUSE_FILTER_IGNORE) {
			const Point2 local = node->get_global_transform_with_canvas().affine_inverse().xform(p_pos);
			if (node->can_drop_data(local, section_root->gui.drag_data)) {
				pointer2d.drop_node = node->get_instance_id();
				return;
			}
			if (node->get_pointer_filter() == Control::MOUSE_FILTER_STOP) {
				return;
			}
		}
		if (ci->is_set_as_top_level()) {
			return;
		}
		ci = ci->get_parent_item();
		if (Object::cast_to<Control>(ci)) {
			return;
		}
	}
}

bool Viewport::_pointer2d_perform_drop() {
	Node2D *node = ObjectDB::get_instance<Node2D>(pointer2d.drop_node);
	pointer2d.drop_node = ObjectID();
	if (!node || !node->is_inside_tree()) {
		return false;
	}
	Viewport *section_root = get_section_root_viewport();
	const Variant dropped = section_root->gui.drag_data;
	const Point2 local = node->get_global_transform_with_canvas().affine_inverse().xform(gui.last_mouse_pos);
	node->drop_data(local, dropped);
	gui.drag_successful = true;
	_gui_end_drag();
	return true;
}

void Viewport::_pointer2d_add_focusable(Node2D *p_node) {
	if (!pointer2d.focusables.has(p_node)) {
		pointer2d.focusables.push_back(p_node);
	}
}

void Viewport::_pointer2d_remove_focusable(Node2D *p_node) {
	pointer2d.focusables.erase(p_node);
	if (pointer2d.focus_node == p_node->get_instance_id()) {
		pointer2d.focus_node = ObjectID();
		p_node->emit_signal(SNAME("input_focus_exited"));
	}
}

void Viewport::_pointer2d_grab_focus(Node2D *p_node) {
	if (pointer2d.focus_node == p_node->get_instance_id()) {
		return;
	}
	gui_release_focus(); // One focus for the GUI and the 2D nodes.
	_pointer2d_release_focus();
	pointer2d.focus_node = p_node->get_instance_id();
	p_node->emit_signal(SNAME("input_focus_entered"));
}

void Viewport::_pointer2d_release_focus() {
	Node2D *node = ObjectDB::get_instance<Node2D>(pointer2d.focus_node);
	pointer2d.focus_node = ObjectID();
	if (node) {
		node->emit_signal(SNAME("input_focus_exited"));
	}
}

// Focus navigation across Node2Ds and Controls.
//
// From a Node2D, ui_left/up/right/down go to the nearest focusable Node2D or Control in that direction and
// ui_focus_next/prev to the next one in tree order, wrapping around; from a Control, the GUI's own choice stands unless a
// focusable Node2D is nearer (or comes first). Only items on the same canvas count, so a HUD in a CanvasLayer never trades
// the focus with the world under the camera; a neighbor path (Control.focus_neighbor_*, Node2D.input_focus_neighbor_*)
// can name either kind anywhere.

static const Vector2 FOCUS_NAV_DIRECTION[4] = { Vector2(-1, 0), Vector2(0, -1), Vector2(1, 0), Vector2(0, 1) };

static Vector2 _focus_center(const CanvasItem *p_item) {
	if (const Control *c = Object::cast_to<Control>(p_item)) {
		return c->get_global_transform_with_canvas().xform(c->get_size() * 0.5);
	}
	const Node2D *node = Object::cast_to<Node2D>(p_item);
	return node->get_global_transform_with_canvas().xform(node->get_layout_rect().get_center());
}

static bool _focus_can_navigate_to(const CanvasItem *p_item) {
	if (const Node2D *node = Object::cast_to<Node2D>(p_item)) {
		return node->get_input_focus_mode() == Control::FOCUS_ALL && node->is_inside_tree() && node->is_visible_in_tree() && node->can_process();
	}
	const Control *c = Object::cast_to<Control>(p_item);
	if (!c || !c->is_inside_tree() || !c->is_visible_in_tree()) {
		return false;
	}
	const Control::FocusMode mode = c->get_focus_mode_with_override();
	return mode == Control::FOCUS_ALL || (mode == Control::FOCUS_ACCESSIBILITY && c->get_tree()->is_accessibility_enabled());
}

// The distance to go along p_direction, with the distance across it counting double; < 0 when not in that direction.
static real_t _focus_score(const Vector2 &p_from, const CanvasItem *p_to, const Vector2 &p_direction) {
	const Vector2 d = _focus_center(p_to) - p_from;
	const real_t along = d.dot(p_direction);
	if (along <= (real_t)CMP_EPSILON) {
		return -1;
	}
	return along + Math::abs(d.cross(p_direction)) * 2;
}

// Whether p_a comes before p_b going forward (or back) through the tree from p_from, wrapping around.
static bool _focus_cyclic_before(const Node *p_a, const Node *p_b, const Node *p_from, bool p_previous) {
	const bool a_wraps = p_previous ? !p_from->is_greater_than(p_a) : !p_a->is_greater_than(p_from);
	const bool b_wraps = p_previous ? !p_from->is_greater_than(p_b) : !p_b->is_greater_than(p_from);
	if (a_wraps != b_wraps) {
		return !a_wraps;
	}
	return p_previous ? p_a->is_greater_than(p_b) : p_b->is_greater_than(p_a);
}

static void _focus_collect_controls(CanvasItem *p_item, LocalVector<CanvasItem *> &r_items) {
	if (!p_item->is_visible()) {
		return;
	}
	if (Object::cast_to<Control>(p_item) && _focus_can_navigate_to(p_item)) {
		r_items.push_back(p_item);
	}
	for (int i = 0; i < p_item->get_child_count(); i++) {
		// Into Node2Ds too: a Control under a Node2D under a Control is not a root.
		CanvasItem *child = Object::cast_to<CanvasItem>(p_item->get_child(i));
		if (child && !child->is_set_as_top_level()) {
			_focus_collect_controls(child, r_items);
		}
	}
}

void Viewport::_focus_collect(RID p_canvas, LocalVector<CanvasItem *> &r_items) const {
	for (Node2D *node : pointer2d.focusables) {
		if (_focus_can_navigate_to(node) && node->get_canvas() == p_canvas) {
			r_items.push_back(node);
		}
	}
	for (const Control *root : gui.roots) {
		if (root->is_visible_in_tree() && root->get_canvas() == p_canvas) {
			_focus_collect_controls(const_cast<Control *>(root), r_items);
		}
	}
}

CanvasItem *Viewport::_focus_find(CanvasItem *p_from, int p_nav) const {
	LocalVector<CanvasItem *> items;
	_focus_collect(p_from->get_canvas(), items);
	CanvasItem *best = nullptr;
	if (p_nav < 4) {
		const Vector2 from = _focus_center(p_from);
		real_t best_score = 0;
		for (CanvasItem *item : items) {
			const real_t score = item == p_from ? -1 : _focus_score(from, item, FOCUS_NAV_DIRECTION[p_nav]);
			if (score >= 0 && (!best || score < best_score)) {
				best = item;
				best_score = score;
			}
		}
		return best;
	}
	const bool previous = p_nav == FOCUS_NAV_PREVIOUS;
	for (CanvasItem *item : items) {
		if (item != p_from && (!best || _focus_cyclic_before(item, best, p_from, previous))) {
			best = item;
		}
	}
	return best;
}

CanvasItem *Viewport::_focus_explicit_target(Node *p_from, int p_nav) const {
	NodePath path;
	if (const Node2D *node = Object::cast_to<Node2D>(p_from)) {
		path = p_nav < 4 ? node->get_input_focus_neighbor(Side(p_nav)) : (p_nav == FOCUS_NAV_NEXT ? node->get_input_focus_next() : node->get_input_focus_previous());
	} else if (const Control *c = Object::cast_to<Control>(p_from)) {
		path = p_nav < 4 ? c->get_focus_neighbor(Side(p_nav)) : (p_nav == FOCUS_NAV_NEXT ? c->get_focus_next() : c->get_focus_previous());
	}
	if (path.is_empty()) {
		return nullptr;
	}
	CanvasItem *target = Object::cast_to<CanvasItem>(p_from->get_node_or_null(path));
	return target && _focus_can_navigate_to(target) ? target : nullptr;
}

// Where the focus goes from a Control instead of p_next, the GUI's own choice: a Node2D, or a Control when the GUI found
// none (as for Controls under a plain Node); nullptr keeps p_next.
CanvasItem *Viewport::_focus_from_control(Control *p_from, Control *p_next, int p_nav) const {
	if (Node2D *node = Object::cast_to<Node2D>(_focus_explicit_target(p_from, p_nav))) {
		return node;
	}
	if (pointer2d.focusables.is_empty()) {
		return nullptr; // No focusable Node2D: the GUI decides alone, as it always has.
	}
	if (p_next == p_from) {
		p_next = nullptr; // What the GUI answers for a Control alone under a plain Node.
	}
	CanvasItem *found = _focus_find(p_from, p_nav);
	if (!found || !p_next) {
		return found;
	}
	if (!Object::cast_to<Node2D>(found)) {
		return nullptr;
	}
	if (p_nav < 4) {
		const Vector2 from = _focus_center(p_from);
		const real_t next_score = _focus_score(from, p_next, FOCUS_NAV_DIRECTION[p_nav]);
		return (next_score < 0 || _focus_score(from, found, FOCUS_NAV_DIRECTION[p_nav]) < next_score) ? found : nullptr;
	}
	return _focus_cyclic_before(found, p_next, p_from, p_nav == FOCUS_NAV_PREVIOUS) ? found : nullptr;
}

void Viewport::_focus_move_to(CanvasItem *p_target) {
	if (Node2D *node = Object::cast_to<Node2D>(p_target)) {
		_pointer2d_grab_focus(node);
	} else if (Control *c = Object::cast_to<Control>(p_target)) {
		play_theme_sound(c->get_theme_sound(SNAME("focus_sound")));
		c->grab_focus();
	}
}

bool Viewport::_pointer2d_focus_input(const Ref<InputEvent> &p_event) {
	Node2D *node = ObjectDB::get_instance<Node2D>(pointer2d.focus_node);
	if (!node || !node->is_inside_tree()) {
		return false;
	}
	if (Ref<InputEventMouse>(p_event).is_valid() || Ref<InputEventScreenTouch>(p_event).is_valid() || Ref<InputEventScreenDrag>(p_event).is_valid() || Ref<InputEventGesture>(p_event).is_valid()) {
		return false; // Pointer events go by position.
	}
	if (node->can_process()) {
		node->_call_focused_input(p_event);
	}
	if (is_input_handled()) {
		return true;
	}
	if (!p_event->is_pressed() || !node->is_inside_tree()) {
		return false;
	}
	int nav;
	if (p_event->is_action_pressed(SNAME("ui_focus_next"), true, true)) {
		nav = FOCUS_NAV_NEXT;
	} else if (p_event->is_action_pressed(SNAME("ui_focus_prev"), true, true)) {
		nav = FOCUS_NAV_PREVIOUS;
	} else if (p_event->is_action_pressed(SNAME("ui_left"), true, true)) {
		nav = SIDE_LEFT;
	} else if (p_event->is_action_pressed(SNAME("ui_right"), true, true)) {
		nav = SIDE_RIGHT;
	} else if (p_event->is_action_pressed(SNAME("ui_up"), true, true)) {
		nav = SIDE_TOP;
	} else if (p_event->is_action_pressed(SNAME("ui_down"), true, true)) {
		nav = SIDE_BOTTOM;
	} else {
		return false;
	}
	CanvasItem *target = _focus_explicit_target(node, nav);
	if (!target) {
		target = _focus_find(node, nav);
	}
	if (target) {
		_focus_move_to(target);
	}
	set_input_as_handled();
	return true;
}

Node2D *Viewport::_pointer2d_tooltip_owner(Node2D *p_node, const Point2 &p_pos, String &r_text) const {
	// The hit node's tooltip, or else the first one of the ancestors that get its events, as with Controls.
	for (const ObjectID &id : pointer2d.hover_hierarchy) {
		Node2D *node = ObjectDB::get_instance<Node2D>(id);
		if (!node) {
			continue;
		}
		r_text = node->get_pointer_tooltip(node->get_global_transform_with_canvas().affine_inverse().xform(p_pos)).strip_edges();
		if (!r_text.is_empty()) {
			return node;
		}
	}
	r_text = String();
	return nullptr;
}

void Viewport::_pointer2d_update_tooltip(Node2D *p_node, const Point2 &p_pos) {
	String text;
	Node2D *owner = _pointer2d_tooltip_owner(p_node, p_pos, text);
	bool shown = false;
	if (gui.tooltip_popup || gui.tooltip_control) {
		if (owner && pointer2d.tooltip_node == owner->get_instance_id() && text == gui.tooltip_text && gui.tooltip_popup) {
			shown = true;
		} else if (gui.tooltip_popup || gui.tooltip_control) {
			_gui_cancel_tooltip();
		}
	}
	if (shown) {
		return;
	}
	if (!owner || !owner->can_process()) {
		if (pointer2d.tooltip_node.is_valid()) {
			_gui_cancel_tooltip();
		}
		return;
	}
	// Restart the delay when the mouse enters another node or moves more than 5 pixels.
	const Vector2 screen_pos = p_node->get_screen_transform().xform(p_node->get_global_transform_with_canvas().affine_inverse().xform(p_pos));
	if (pointer2d.tooltip_node != owner->get_instance_id() || gui.tooltip_pos.distance_squared_to(screen_pos) > 25) {
		if (gui.tooltip_timer.is_valid()) {
			gui.tooltip_timer->release_connections();
		}
		pointer2d.tooltip_node = owner->get_instance_id();
		gui.tooltip_text = text;
		gui.tooltip_pos = screen_pos;
		gui.tooltip_timer = get_tree()->create_timer(GLOBAL_GET("gui/timers/tooltip_delay_sec")); // Read here, so a change at run time applies.
		gui.tooltip_timer->set_ignore_time_scale(true);
		gui.tooltip_timer->connect("timeout", callable_mp(this, &Viewport::_pointer2d_show_tooltip));
	}
}

void Viewport::_pointer2d_show_tooltip() {
	Node2D *owner = ObjectDB::get_instance<Node2D>(pointer2d.tooltip_node);
	if (!owner || !owner->is_inside_tree() || !pointer2d.hover_hierarchy.has(pointer2d.tooltip_node)) {
		return;
	}
	gui.tooltip_text = owner->get_pointer_tooltip(owner->get_global_transform_with_canvas().affine_inverse().xform(gui.last_mouse_pos)).strip_edges();
	if (gui.tooltip_text.is_empty()) {
		return;
	}
	if (gui.tooltip_popup) {
		memdelete(gui.tooltip_popup);
		gui.tooltip_popup = nullptr;
	}
	const ObjectID id = pointer2d.tooltip_node;
	_gui_popup_tooltip(owner, nullptr, Node::AUTO_TRANSLATE_MODE_INHERIT);
	pointer2d.tooltip_node = id;
}

void Viewport::_pointer2d_update_cursor(Node2D *p_node) {
	if (!DisplayServer::get_singleton()->has_feature(DisplayServerEnums::FEATURE_CURSOR_SHAPE) || get_section_root_viewport()->gui.global_dragging) {
		return;
	}
	DisplayServerEnums::CursorShape shape = (DisplayServerEnums::CursorShape)Input::get_singleton()->get_default_cursor_shape();
	for (const ObjectID &id : pointer2d.hover_hierarchy) {
		Node2D *node = ObjectDB::get_instance<Node2D>(id);
		if (node && node->get_pointer_cursor_shape() != Control::CURSOR_ARROW) {
			shape = (DisplayServerEnums::CursorShape)node->get_pointer_cursor_shape();
			break;
		}
	}
	if (pointer2d.hover_hierarchy.is_empty() && p_node && p_node->get_pointer_cursor_shape() != Control::CURSOR_ARROW) {
		shape = (DisplayServerEnums::CursorShape)p_node->get_pointer_cursor_shape(); // Captured, and the pointer left it.
	}
	DisplayServer::get_singleton()->cursor_set_shape(shape);
}

bool Viewport::_pointer2d_input_event(const Ref<InputEvent> &p_event, bool p_handled) {
	if (pointer2d.targets.is_empty() && pointer2d.capture.is_empty()) {
		return false;
	}

	Ref<InputEventMouseButton> mb = p_event;
	Ref<InputEventMouseMotion> mm = p_event;
	Ref<InputEventScreenTouch> st = p_event;
	Ref<InputEventScreenDrag> sd = p_event;
	Ref<InputEventGesture> ge = p_event;
	int pointer = -1; // The mouse; a touch uses its index.
	Point2 pos;
	if (mb.is_valid() || mm.is_valid()) {
		pos = Ref<InputEventMouse>(p_event)->get_position();
	} else if (st.is_valid()) {
		pointer = st->get_index();
		pos = st->get_position();
	} else if (sd.is_valid()) {
		pointer = sd->get_index();
		pos = sd->get_position();
	} else if (ge.is_valid()) {
		pos = ge->get_position();
	} else {
		return false;
	}

	const bool is_wheel = mb.is_valid() && (mb->get_button_index() == MouseButton::WHEEL_UP || mb->get_button_index() == MouseButton::WHEEL_DOWN || mb->get_button_index() == MouseButton::WHEEL_LEFT || mb->get_button_index() == MouseButton::WHEEL_RIGHT);
	const bool is_press = (mb.is_valid() && mb->is_pressed() && !is_wheel) || (st.is_valid() && st->is_pressed());
	const bool is_release = (mb.is_valid() && !mb->is_pressed() && !is_wheel && mb->get_button_mask().is_empty()) || (st.is_valid() && !st->is_pressed());

	// A pressed pointer stays with the node it pressed until it is released, wherever it goes.
	if (!ge.is_valid()) {
		HashMap<int, ObjectID>::Iterator captured = pointer2d.capture.find(pointer);
		if (captured) {
			Node2D *node = ObjectDB::get_instance<Node2D>(captured->value);
			if (is_release) {
				pointer2d.capture.remove(captured);
			}
			if (p_handled) {
				return false;
			}
			if (node && node->is_inside_tree()) {
				if (mm.is_valid() && !pointer2d.drag_attempted && mm->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
					pointer2d.drag_accum += mm->get_relative();
					if (pointer2d.drag_accum.length() > gui.drag_threshold) {
						pointer2d.drag_attempted = true;
						if (_pointer2d_try_drag(node)) {
							return true; // The GUI's drag and drop takes over.
						}
					}
				}
				if (mm.is_valid()) {
					_pointer2d_update_cursor(node);
				}
				_pointer2d_call_input(node, p_event);
				return true;
			}
		}
	}
	if (p_handled) {
		return false;
	}

	// The GUI already has this pointer (a Control was pressed, or a drag is under way).
	if (mb.is_valid() || mm.is_valid() || ge.is_valid()) {
		if (gui.mouse_focus || gui.dragging || get_section_root_viewport()->gui.global_dragging) {
			return false;
		}
		if (mm.is_valid() && !gui.mouse_in_viewport) {
			return false;
		}
	} else if (gui.touch_focus.has(pointer)) {
		return false;
	}

	Control *control = nullptr;
	Node2D *node = _pointer2d_resolve(pos, control);
	if (!node) {
		return false;
	}
	if (is_press && mb.is_valid()) {
		// The first node in the chain that takes focus by click, as with Controls.
		for (CanvasItem *ci = node; ci;) {
			Node2D *focus = Object::cast_to<Node2D>(ci);
			if (focus && focus->get_input_focus_mode() != Control::FOCUS_NONE) {
				if (focus->is_inside_tree()) {
					_pointer2d_grab_focus(focus);
				}
				break;
			}
			if (focus && focus->get_pointer_filter() == Control::MOUSE_FILTER_STOP) {
				break;
			}
			if (ci->is_set_as_top_level()) {
				break;
			}
			ci = ci->get_parent_item();
			if (Object::cast_to<Control>(ci)) {
				break;
			}
		}
	}
	if (is_press && !gui.touch_focus.has(pointer)) {
		pointer2d.capture[pointer] = node->get_instance_id();
		if (mb.is_valid() && mb->get_button_index() == MouseButton::LEFT) {
			pointer2d.drag_accum = Vector2();
			pointer2d.drag_press_pos = pos;
			pointer2d.drag_attempted = false;
		}
	}
	if (mm.is_valid() && mm->get_button_mask().is_empty()) {
		_pointer2d_update_tooltip(node, pos);
	} else if (mb.is_valid() || mm.is_valid() || ge.is_valid()) {
		_gui_cancel_tooltip();
	}
	if (mm.is_valid()) {
		_pointer2d_update_cursor(node);
	}
	_pointer2d_call_input(node, p_event);
	return true;
}

bool Viewport::_gui_drop(Control *p_at_control, Point2 p_at_pos, bool p_just_check) {
	// Attempt drop, try parent controls too.
	CanvasItem *ci = p_at_control;
	Viewport *section_root = get_section_root_viewport();
	while (ci) {
		Control *control = Object::cast_to<Control>(ci);
		if (control) {
			if (control->can_drop_data(p_at_pos, section_root->gui.drag_data)) {
				if (!p_just_check) {
					control->drop_data(p_at_pos, section_root->gui.drag_data);
				}

				return true;
			}

			if (control->get_mouse_filter_with_override() == Control::MOUSE_FILTER_STOP) {
				break;
			}
		}

		p_at_pos = ci->get_transform().xform(p_at_pos);

		if (ci->is_set_as_top_level()) {
			break;
		}

		ci = ci->get_parent_item();
	}

	return false;
}

void Viewport::_gui_input_event(Ref<InputEvent> p_event) {
	ERR_FAIL_COND(p_event.is_null());

	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid()) {
		Point2 mpos = mb->get_position();
		if (mb->is_pressed()) {
			if (gui.dragging && mb->get_button_index() == MouseButton::RIGHT) {
				_perform_drop();
				set_input_as_handled();
				return;
			}
			MouseButtonMask button_mask = mouse_button_to_mask(mb->get_button_index());
			if (!gui.mouse_focus_mask.is_empty() && !gui.mouse_focus_mask.has_flag(button_mask)) {
				if (!gui.mouse_focus) {
					return;
				}

				// Do not steal mouse focus and stuff while a focus mask without the current mouse button exists.
				gui.mouse_focus_mask.set_flag(button_mask);
			} else {
				gui.mouse_focus = gui_find_control(mpos);

				if (!gui.mouse_focus) {
					// Focus should be hidden on click even if the focus holder didn't change.
					if (gui.key_focus && mb->get_button_index() == MouseButton::LEFT && _can_hide_focus_state()) {
						gui.hide_focus = true;
						gui.key_focus->queue_redraw();
					}

					return;
				}

				gui.mouse_focus_mask.set_flag(mouse_button_to_mask(mb->get_button_index()));

				if (mb->get_button_index() == MouseButton::LEFT) {
					gui.drag_accum = Vector2();
					gui.drag_attempted = false;
				}
			}
			DEV_ASSERT(gui.mouse_focus);

			mb = mb->xformed_by(Transform2D()); // Make a copy of the event.

			Point2 pos = gui.mouse_focus->get_global_transform_with_canvas().affine_inverse().xform(mpos);
			mb->set_position(pos);

#ifdef DEBUG_ENABLED
			if (EngineDebugger::get_singleton()) {
				Array arr = { gui.mouse_focus->get_path(), gui.mouse_focus->get_class() };
				EngineDebugger::get_singleton()->send_message("scene:click_ctrl", arr);
			}
#endif

			if (mb->get_button_index() == MouseButton::LEFT) { // Assign focus.
				CanvasItem *ci = gui.mouse_focus;
				while (ci) {
					Control *control = Object::cast_to<Control>(ci);
					if (control) {
						if (control->_is_focusable()) {
							// Grabbing unhovered focus can cause issues when mouse is dragged
							// with another button held down.
							if (gui.mouse_over_hierarchy.has(control->get_instance_id())) {
								// Don't play a sound when the focus comes from a click.
								// Also, hide the focus when it comes from a click.
								control->grab_focus(true);
							}
							break;
						}

						if (control->get_mouse_filter_with_override() == Control::MOUSE_FILTER_STOP) {
							break;
						}
					}

					if (ci->is_set_as_top_level()) {
						break;
					}

					ci = ci->get_parent_item();
				}
			}

			if (gui.mouse_focus && gui.mouse_focus->can_process()) {
				_gui_call_input(gui.mouse_focus, mb);
			}

			if (gui.dragging && mb->get_button_index() == MouseButton::LEFT) {
				// Alternate drop use (when using force_drag(), as proposed by #5342).
				_perform_drop(gui.mouse_focus);
			}

			_gui_cancel_tooltip();
		} else {
			if (gui.dragging && mb->get_button_index() == MouseButton::LEFT) {
				if (gui.drag_mouse_over || !_pointer2d_perform_drop()) {
					_perform_drop(gui.drag_mouse_over);
				}
			}

			gui.mouse_focus_mask.clear_flag(mouse_button_to_mask(mb->get_button_index())); // Remove from mask.

			if (!gui.mouse_focus) {
				// Release event is only sent if a mouse focus (previously pressed button) exists.
				return;
			}

			mb = mb->xformed_by(Transform2D()); // Make a copy.
			Point2 pos = gui.mouse_focus->get_global_transform_with_canvas().affine_inverse().xform(mpos);
			mb->set_position(pos);

			Control *mouse_focus = gui.mouse_focus;

			// Disable mouse focus if needed before calling input,
			// this makes popups on mouse press event work better,
			// as the release will never be received otherwise.
			if (gui.mouse_focus_mask.is_empty()) {
				gui.mouse_focus = nullptr;
			}

			if (mouse_focus && mouse_focus->can_process()) {
				_gui_call_input(mouse_focus, mb);
			}
		}
	}

	Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid()) {
		Point2 mpos = mm->get_position();

		// Drag & drop.
		Viewport *section_root = get_section_root_viewport();
		if (!gui.drag_attempted && gui.mouse_focus && section_root && !section_root->gui.global_dragging && (mm->get_button_mask().has_flag(MouseButtonMask::LEFT))) {
			gui.drag_accum += mm->get_relative();
			real_t len = gui.drag_accum.length();
			if (len > gui.drag_threshold) {
				{ // Attempt grab, try parent controls too.
					CanvasItem *ci = gui.mouse_focus;
					while (ci) {
						Control *control = Object::cast_to<Control>(ci);
						if (control) {
							section_root->gui.global_dragging = true;
							section_root->gui.drag_data = control->get_drag_data(control->get_global_transform_with_canvas().affine_inverse().xform(mpos - gui.drag_accum));
							if (section_root->gui.drag_data.get_type() != Variant::NIL) {
								gui.mouse_focus = nullptr;
								gui.mouse_focus_mask.clear();
								gui.dragging = true;
								break;
							} else {
								Control *drag_preview = _gui_get_drag_preview();
								if (drag_preview) {
									ERR_PRINT("Don't set a drag preview and return null data. Preview was deleted and drag request ignored.");
									memdelete(drag_preview);
									gui.drag_preview_id = ObjectID();
								}
								section_root->gui.global_dragging = false;
							}

							if (control->get_mouse_filter_with_override() == Control::MOUSE_FILTER_STOP) {
								break;
							}
						}

						if (ci->is_set_as_top_level()) {
							break;
						}

						ci = ci->get_parent_item();
					}
				}

				gui.drag_attempted = true;
				if (gui.dragging) {
					Viewport::_propagate_drag_notification(section_root, NOTIFICATION_DRAG_BEGIN);
				}
			}
		}

		Control *over = nullptr;
		if (gui.mouse_focus) {
			over = gui.mouse_focus;
		} else if (gui.mouse_in_viewport) {
			over = gui_find_control(mpos);
		}

		DisplayServerEnums::CursorShape ds_cursor_shape = (DisplayServerEnums::CursorShape)Input::get_singleton()->get_default_cursor_shape();

		if (over) {
			Transform2D localizer = over->get_global_transform_with_canvas().affine_inverse();
			Size2 pos = localizer.xform(mpos);
			Vector2 velocity = localizer.basis_xform(mm->get_velocity());
			Vector2 rel = localizer.basis_xform(mm->get_relative());

			mm = mm->xformed_by(Transform2D()); // Make a copy.

			mm->set_global_position(mpos);
			mm->set_velocity(velocity);
			mm->set_relative(rel);

			// Nothing pressed.
			if (mm->get_button_mask().is_empty()) {
				bool is_tooltip_shown = false;

				if (gui.tooltip_popup) {
					if (gui.tooltip_control) {
						String tooltip = _gui_get_tooltip(over, gui.tooltip_control->get_global_transform_with_canvas().affine_inverse().xform(mpos));
						tooltip = tooltip.strip_edges();

						if (tooltip != gui.tooltip_text) {
							_gui_cancel_tooltip();
						} else {
							is_tooltip_shown = true;
						}
					} else {
						_gui_cancel_tooltip();
					}
				}

				// Reset the timer if the mouse has moved more than 5 pixels or has entered a new control.
				if (!is_tooltip_shown && over->can_process()) {
					Vector2 new_tooltip_pos = over->get_screen_transform().xform(pos);
					if (over != gui.tooltip_control || gui.tooltip_pos.distance_squared_to(new_tooltip_pos) > 25) {
						if (gui.tooltip_timer.is_valid()) {
							gui.tooltip_timer->release_connections();
						}
						gui.tooltip_control = over;
						gui.tooltip_pos = new_tooltip_pos;
						gui.tooltip_timer = get_tree()->create_timer(GLOBAL_GET("gui/timers/tooltip_delay_sec")); // Read here, so a change at run time applies.
						gui.tooltip_timer->set_ignore_time_scale(true);
						gui.tooltip_timer->connect("timeout", callable_mp(this, &Viewport::_gui_show_tooltip));
					}
				}
			}

			mm->set_position(pos);

			Control::CursorShape cursor_shape = Control::CURSOR_ARROW;
			{
				Control *c = over;
				Vector2 cpos = pos;
				while (c) {
					if (!gui.mouse_focus_mask.is_empty() || c->has_point(cpos)) {
						cursor_shape = c->get_cursor_shape(cpos);
					} else {
						cursor_shape = Control::CURSOR_ARROW;
					}
					cpos = c->get_transform().xform(cpos);
					if (cursor_shape != Control::CURSOR_ARROW) {
						break;
					}
					if (c->get_mouse_filter_with_override() == Control::MOUSE_FILTER_STOP) {
						break;
					}
					if (c->is_set_as_top_level()) {
						break;
					}
					c = c->get_parent_control();
				}
			}

			ds_cursor_shape = (DisplayServerEnums::CursorShape)cursor_shape;

			if (over->can_process()) {
				_gui_call_input(over, mm);
			}
		}

		if (gui.dragging) {
			// Handle drag & drop. This happens in the viewport where dragging started.

			Control *drag_preview = _gui_get_drag_preview();
			if (drag_preview) {
				Vector2 pos = drag_preview->get_canvas_transform().affine_inverse().xform(mpos);
				drag_preview->set_position(pos);
			}

			gui.drag_mouse_over = section_root->gui.target_control;
			if (!gui.drag_mouse_over && pointer2d.drop_node.is_valid()) {
				ds_cursor_shape = DisplayServerEnums::CURSOR_CAN_DROP;
			}
			if (gui.drag_mouse_over) {
				if (!_gui_drop(gui.drag_mouse_over, gui.drag_mouse_over->get_local_mouse_position(), true)) {
					gui.drag_mouse_over = nullptr;
				}
				if (gui.drag_mouse_over) {
					ds_cursor_shape = DisplayServerEnums::CURSOR_CAN_DROP;
				} else {
					ds_cursor_shape = DisplayServerEnums::CURSOR_FORBIDDEN;
				}
			}
		}

		if (DisplayServer::get_singleton()->has_feature(DisplayServerEnums::FEATURE_CURSOR_SHAPE) && (gui.dragging || (!section_root->gui.global_dragging && !Object::cast_to<SubViewportContainer>(over)))) {
			// If dragging is active, then set the cursor shape only from the Viewport where dragging started.
			// If dragging is inactive, then set the cursor shape only when not over a SubViewportContainer.
			DisplayServer::get_singleton()->cursor_set_shape(ds_cursor_shape);
		}
	}

	Ref<InputEventScreenTouch> touch_event = p_event;
	if (touch_event.is_valid()) {
		Size2 pos = touch_event->get_position();
		const int touch_index = touch_event->get_index();
		if (touch_event->is_pressed()) {
			Control *over = gui_find_control(pos);
			if (over) {
				gui.touch_focus[touch_index] = over->get_instance_id();
				if (over->can_process()) {
					touch_event = touch_event->xformed_by(Transform2D()); // Make a copy.
					pos = over->get_global_transform_with_canvas().affine_inverse().xform(pos);
					touch_event->set_position(pos);
					_gui_call_input(over, touch_event);
				}
				return;
			}
		} else {
			ObjectID control_id = gui.touch_focus[touch_index];
			Control *over = control_id.is_valid() ? ObjectDB::get_instance<Control>(control_id) : nullptr;
			if (over && over->can_process()) {
				touch_event = touch_event->xformed_by(Transform2D()); // Make a copy.
				pos = over->get_global_transform_with_canvas().affine_inverse().xform(pos);
				touch_event->set_position(pos);

				_gui_call_input(over, touch_event);
			}
			gui.touch_focus.erase(touch_index);
			return;
		}
	}

	Ref<InputEventGesture> gesture_event = p_event;
	if (gesture_event.is_valid()) {
		_gui_cancel_tooltip();

		Size2 pos = gesture_event->get_position();

		Control *over = gui_find_control(pos);
		if (over) {
			if (over->can_process()) {
				gesture_event = gesture_event->xformed_by(Transform2D()); // Make a copy.
				pos = over->get_global_transform_with_canvas().affine_inverse().xform(pos);
				gesture_event->set_position(pos);
				_gui_call_input(over, gesture_event);
			}
			return;
		}
	}

	Ref<InputEventScreenDrag> drag_event = p_event;
	if (drag_event.is_valid()) {
		const int drag_event_index = drag_event->get_index();
		ObjectID control_id = gui.touch_focus[drag_event_index];
		Control *over = control_id.is_valid() ? ObjectDB::get_instance<Control>(control_id) : nullptr;
		if (!over) {
			over = gui_find_control(drag_event->get_position());
		}
		if (over) {
			if (over->can_process()) {
				Transform2D localizer = over->get_global_transform_with_canvas().affine_inverse();
				Size2 pos = localizer.xform(drag_event->get_position());
				Vector2 velocity = localizer.basis_xform(drag_event->get_velocity());
				Vector2 rel = localizer.basis_xform(drag_event->get_relative());

				drag_event = drag_event->xformed_by(Transform2D()); // Make a copy.

				drag_event->set_velocity(velocity);
				drag_event->set_relative(rel);
				drag_event->set_position(pos);

				_gui_call_input(over, drag_event);
			}

			return;
		}
	}

	if (mm.is_null() && mb.is_null() && p_event->is_action_type()) {
		if (gui.dragging && p_event->is_action_pressed(SNAME("ui_cancel")) && Input::get_singleton()->is_action_just_pressed(SNAME("ui_cancel"))) {
			_perform_drop();
			set_input_as_handled();
			return;
		}

		if (p_event->is_action_pressed(SNAME("ui_cancel"))) {
			// Cancel tooltip timer or hide tooltip when pressing Escape (this is standard behavior in most applications).
			Control *tooltip_control = gui.tooltip_control;
			_gui_cancel_tooltip();
			if (gui.tooltip_popup) {
				// Some platforms send a mouse motion event when the tooltip is destroyed under the cursor.
				// Remember the tooltip control, so that the tooltip timer is not immediately restarted
				// by a mouse event triggered upon the tooltip closing.
				gui.tooltip_control = tooltip_control;
				// If a tooltip was hidden, prevent other actions associated with `ui_cancel` from occurring.
				// For instance, this prevents the node from being deselected when pressing Escape
				// to hide a documentation tooltip in the inspector.
				set_input_as_handled();
				return;
			}
		}

		if (gui.key_focus && !gui.key_focus->is_visible_in_tree()) {
			gui.key_focus->release_focus();
		}

		if (gui.key_focus) {
			if (gui.key_focus->can_process()) {
				gui.key_focus->_call_gui_input(p_event);
			}

			if (is_input_handled()) {
				return;
			}
		}

		Control *from = gui.key_focus ? gui.key_focus : nullptr;
		if (!from) {
			for (int i = 0; i < get_child_count(true); i++) {
				Control *c = Object::cast_to<Control>(get_child(i, true));
				if (!c || !c->is_visible_in_tree() || c->is_set_as_top_level()) {
					continue;
				}

				from = c;
				break;
			}
		}

		if (from && p_event->is_pressed()) {
			Control *next = nullptr;
			int nav = -1;
			bool show_focus = false;

			Ref<InputEventJoypadMotion> joypadmotion_event = p_event;
			if (joypadmotion_event.is_valid()) {
				Input *input = Input::get_singleton();

				if (p_event->is_action_pressed(SNAME("ui_focus_next")) && input->is_action_just_pressed_by_event(SNAME("ui_focus_next"), p_event)) {
					next = from->find_next_valid_focus();
					nav = FOCUS_NAV_NEXT;
					show_focus = true;
				}

				if (p_event->is_action_pressed(SNAME("ui_focus_prev")) && input->is_action_just_pressed_by_event(SNAME("ui_focus_prev"), p_event)) {
					next = from->find_prev_valid_focus();
					nav = FOCUS_NAV_PREVIOUS;
					show_focus = true;
				}

				if (p_event->is_action_pressed(SNAME("ui_accessibility_drag_and_drop")) && input->is_action_just_pressed_by_event(SNAME("ui_accessibility_drag_and_drop"), p_event)) {
					if (gui_is_dragging()) {
						from->accessibility_drop();
					} else {
						from->accessibility_drag();
					}
				}

				if (p_event->is_action_pressed(SNAME("ui_up")) && input->is_action_just_pressed_by_event(SNAME("ui_up"), p_event)) {
					next = from->_get_focus_neighbor(SIDE_TOP);
					nav = SIDE_TOP;
					show_focus = true;
				}

				if (p_event->is_action_pressed(SNAME("ui_left")) && input->is_action_just_pressed_by_event(SNAME("ui_left"), p_event)) {
					next = from->_get_focus_neighbor(SIDE_LEFT);
					nav = SIDE_LEFT;
					show_focus = true;
				}

				if (p_event->is_action_pressed(SNAME("ui_right")) && input->is_action_just_pressed_by_event(SNAME("ui_right"), p_event)) {
					next = from->_get_focus_neighbor(SIDE_RIGHT);
					nav = SIDE_RIGHT;
					show_focus = true;
				}

				if (p_event->is_action_pressed(SNAME("ui_down")) && input->is_action_just_pressed_by_event(SNAME("ui_down"), p_event)) {
					next = from->_get_focus_neighbor(SIDE_BOTTOM);
					nav = SIDE_BOTTOM;
					show_focus = true;
				}
			} else {
				if (p_event->is_action_pressed(SNAME("ui_focus_next"), true, true)) {
					next = from->find_next_valid_focus();
					nav = FOCUS_NAV_NEXT;
					show_focus = true;
				}

				if (p_event->is_action_pressed(SNAME("ui_focus_prev"), true, true)) {
					next = from->find_prev_valid_focus();
					nav = FOCUS_NAV_PREVIOUS;
					show_focus = true;
				}

				if (p_event->is_action_pressed(SNAME("ui_accessibility_drag_and_drop"), true, true)) {
					if (gui_is_dragging()) {
						from->accessibility_drop();
					} else {
						from->accessibility_drag();
					}
				}

				if (p_event->is_action_pressed(SNAME("ui_up"), true, true)) {
					next = from->_get_focus_neighbor(SIDE_TOP);
					nav = SIDE_TOP;
					show_focus = true;
				}

				if (p_event->is_action_pressed(SNAME("ui_left"), true, true)) {
					next = from->_get_focus_neighbor(SIDE_LEFT);
					nav = SIDE_LEFT;
					show_focus = true;
				}

				if (p_event->is_action_pressed(SNAME("ui_right"), true, true)) {
					next = from->_get_focus_neighbor(SIDE_RIGHT);
					nav = SIDE_RIGHT;
					show_focus = true;
				}

				if (p_event->is_action_pressed(SNAME("ui_down"), true, true)) {
					next = from->_get_focus_neighbor(SIDE_BOTTOM);
					nav = SIDE_BOTTOM;
					show_focus = true;
				}
			}

			if (nav >= 0 && from == gui.key_focus) {
				CanvasItem *target = _focus_from_control(from, next, nav);
				if (target) {
					_focus_move_to(target);
					set_input_as_handled();
					return;
				}
			}

			if (next) {
				play_theme_sound(next->get_theme_sound(SNAME("focus_sound")));
				next->grab_focus();
				set_input_as_handled();
			} else if (show_focus && gui.hide_focus && gui.key_focus) {
				// Show focus even it the holder didn't change, as visual feedback.
				gui.hide_focus = false;
				gui.key_focus->queue_redraw();
			}
		}
	}
}

void Viewport::_perform_drop(Control *p_control) {
	gui_perform_drop_at(p_control ? p_control->get_local_mouse_position() : Vector2(), p_control);
}

void Viewport::gui_perform_drop_at(const Point2 &p_pos, Control *p_control) {
	// Without any arguments, simply cancel Drag and Drop.
	if (p_control) {
		gui.drag_successful = _gui_drop(p_control, p_pos, false);
	} else {
		gui.drag_successful = false;
	}
	_gui_end_drag();
}

void Viewport::_gui_end_drag() {
	Control *drag_preview = _gui_get_drag_preview();
	if (drag_preview) {
		memdelete(drag_preview);
		gui.drag_preview_id = ObjectID();
	}

	Viewport *section_root = get_section_root_viewport();
	section_root->gui.drag_data = Variant();
	gui.dragging = false;
	gui.drag_description = String();
	section_root->gui.global_dragging = false;
	gui.drag_mouse_over = nullptr;
	Viewport::_propagate_drag_notification(section_root, NOTIFICATION_DRAG_END);
	// Display the new cursor shape instantly.
	update_mouse_cursor_state();
}

void Viewport::_gui_cleanup_internal_state(Ref<InputEvent> p_event) {
	ERR_FAIL_COND(p_event.is_null());

	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid()) {
		if (!mb->is_pressed()) {
			gui.mouse_focus_mask.clear_flag(mouse_button_to_mask(mb->get_button_index())); // Remove from mask.
		}
	}
}

List<Control *>::Element *Viewport::_gui_add_root_control(Control *p_control) {
	gui.roots_order_dirty = true;
	return gui.roots.push_back(p_control);
}

void Viewport::gui_set_root_order_dirty() {
	ERR_MAIN_THREAD_GUARD;
	gui.roots_order_dirty = true;
}

void Viewport::_gui_force_drag_start() {
	Viewport *section_root = get_section_root_viewport();
	section_root->gui.global_dragging = true;
}

void Viewport::_gui_force_drag_cancel() {
	Viewport *section_root = get_section_root_viewport();
	section_root->gui.global_dragging = false;
}

void Viewport::_gui_force_drag(Control *p_base, const Variant &p_data, Control *p_control) {
	ERR_FAIL_COND_MSG(p_data.get_type() == Variant::NIL, "Drag data must be a value.");

	Viewport *section_root = get_section_root_viewport();
	ERR_FAIL_COND(!section_root->gui.global_dragging);

	gui.dragging = true;
	section_root->gui.drag_data = p_data;
	gui.mouse_focus = nullptr;
	gui.mouse_focus_mask.clear();

	if (p_control) {
		_gui_set_drag_preview(p_base, p_control);
	}
	Viewport::_propagate_drag_notification(section_root, NOTIFICATION_DRAG_BEGIN);
}

void Viewport::_gui_set_drag_preview(Control *p_base, Control *p_control) {
	ERR_FAIL_NULL(p_control);
	ERR_FAIL_COND(p_control->is_inside_tree());
	ERR_FAIL_COND(p_control->get_parent() != nullptr);

	Control *drag_preview = _gui_get_drag_preview();
	memdelete(drag_preview);
	p_control->set_as_top_level(true);
	p_control->set_position(gui.last_mouse_pos);
	p_base->get_root_parent_control()->add_child(p_control); // Add as child of viewport.
	p_control->move_to_front();

	gui.drag_preview_id = p_control->get_instance_id();
}

Control *Viewport::_gui_get_drag_preview() {
	if (gui.drag_preview_id.is_null()) {
		return nullptr;
	} else {
		Control *drag_preview = ObjectDB::get_instance<Control>(gui.drag_preview_id);
		if (!drag_preview) {
			ERR_PRINT("Don't free the control set as drag preview.");
			gui.drag_preview_id = ObjectID();
		}
		return drag_preview;
	}
}

void Viewport::_gui_remove_root_control(List<Control *>::Element *RI) {
	gui.roots.erase(RI);
}

void Viewport::_gui_unfocus_control(Control *p_control) {
	if (gui.key_focus == p_control) {
		gui.key_focus->release_focus();
	}
}

void Viewport::_gui_hide_control(Control *p_control) {
	if (gui.mouse_focus == p_control) {
		_drop_mouse_focus();
	}

	if (gui.key_focus == p_control) {
		gui_release_focus();
	}
	ObjectID over_id = p_control ? p_control->get_instance_id() : ObjectID();
	if (gui.mouse_over == over_id || gui.mouse_over_hierarchy.has(over_id)) {
		_drop_mouse_over(p_control->get_parent_control());
	}
	if (gui.drag_mouse_over == p_control) {
		gui.drag_mouse_over = nullptr;
	}
	if (gui.tooltip_control == p_control) {
		_gui_cancel_tooltip();
	}
}

void Viewport::_gui_remove_control(Control *p_control) {
	if (gui.mouse_focus == p_control) {
		gui.mouse_focus = nullptr;
		gui.mouse_focus_mask.clear();
	}
	if (gui.key_focus == p_control) {
		gui.key_focus = nullptr;
	}
	ObjectID over_id = p_control ? p_control->get_instance_id() : ObjectID();
	if (gui.mouse_over == over_id || gui.mouse_over_hierarchy.has(over_id)) {
		_drop_mouse_over(p_control->get_parent_control());
	}
	if (gui.drag_mouse_over == p_control) {
		gui.drag_mouse_over = nullptr;
	}
	if (gui.tooltip_control == p_control) {
		gui.tooltip_control = nullptr;
	}
}

void Viewport::play_theme_sound(const Ref<AudioStream> &p_stream) {
	ERR_MAIN_THREAD_GUARD;
	if (p_stream.is_null() || !get_tree()) {
		return;
	}

	get_tree()->play_theme_sound(p_stream);
}

void Viewport::canvas_item_top_level_changed() {
	_gui_update_mouse_over();
}

void Viewport::_gui_update_mouse_over() {
	if (gui.mouse_over.is_null() || gui.mouse_over_hierarchy.is_empty()) {
		return;
	}

	if (gui.sending_mouse_enter_exit_notifications) {
		// If notifications are already being sent, delay call to next frame.
		if (get_tree() && !get_tree()->is_connected(SNAME("process_frame"), callable_mp(this, &Viewport::_gui_update_mouse_over))) {
			get_tree()->connect(SNAME("process_frame"), callable_mp(this, &Viewport::_gui_update_mouse_over), CONNECT_ONE_SHOT);
		}
		return;
	}

	// Rebuild the mouse over hierarchy.
	LocalVector<ObjectID> new_mouse_over_hierarchy;
	LocalVector<ObjectID> needs_enter;
	LocalVector<int> needs_exit;

	CanvasItem *over = ObjectDB::get_instance<CanvasItem>(gui.mouse_over);
	CanvasItem *ancestor = over;
	bool removing = false;
	bool reached_top = false;
	while (ancestor) {
		Control *ancestor_control = Object::cast_to<Control>(ancestor);
		if (ancestor_control) {
			ObjectID ancestor_control_id = ancestor_control->get_instance_id();
			int found = gui.mouse_over_hierarchy.find(ancestor_control_id);
			if (found >= 0) {
				// Remove the node if the propagation chain has been broken or it is now MOUSE_FILTER_IGNORE.
				if (removing || ancestor_control->get_mouse_filter_with_override() == Control::MOUSE_FILTER_IGNORE) {
					needs_exit.push_back(found);
				}
			}
			if (found == 0) {
				if (removing) {
					// Stop if the chain has been broken and the top of the hierarchy has been reached.
					break;
				}
				reached_top = true;
			}
			if (!removing && ancestor_control->get_mouse_filter_with_override() != Control::MOUSE_FILTER_IGNORE) {
				new_mouse_over_hierarchy.push_back(ancestor_control_id);
				// Add the node if it was not found and it is now not MOUSE_FILTER_IGNORE.
				if (found < 0) {
					needs_enter.push_back(ancestor_control_id);
				}
			}
			if (ancestor_control->get_mouse_filter_with_override() == Control::MOUSE_FILTER_STOP) {
				// MOUSE_FILTER_STOP breaks the propagation chain.
				if (reached_top) {
					break;
				}
				removing = true;
			}
		}
		if (ancestor->is_set_as_top_level()) {
			// Top level breaks the propagation chain.
			if (reached_top) {
				break;
			} else {
				removing = true;
				ancestor = Object::cast_to<CanvasItem>(ancestor->get_parent());
				continue;
			}
		}
		ancestor = ancestor->get_parent_item();
	}
	if (needs_exit.is_empty() && needs_enter.is_empty()) {
		return;
	}

	gui.sending_mouse_enter_exit_notifications = true;

	// Send Mouse Exit Self notification.
	if (over && !needs_exit.is_empty() && needs_exit[0] == (int)gui.mouse_over_hierarchy.size() - 1) {
		over->notification(Control::NOTIFICATION_MOUSE_EXIT_SELF);
		gui.mouse_over = ObjectID();
	}

	// Send Mouse Exit notifications.
	for (int exit_control_index : needs_exit) {
		Control *ctrl = ObjectDB::get_instance<Control>(gui.mouse_over_hierarchy[exit_control_index]);
		if (ctrl) {
			ctrl->notification(Control::NOTIFICATION_MOUSE_EXIT);
			ctrl->emit_signal(SceneStringName(mouse_exited));
		}
	}

	// Update the mouse over hierarchy.
	gui.mouse_over_hierarchy.resize(new_mouse_over_hierarchy.size());
	for (int i = 0; i < (int)new_mouse_over_hierarchy.size(); i++) {
		gui.mouse_over_hierarchy[i] = new_mouse_over_hierarchy[new_mouse_over_hierarchy.size() - 1 - i];
	}

	// Send Mouse Enter notifications.
	for (int i = (int)needs_enter.size() - 1; i >= 0; i--) {
		Control *ctrl = ObjectDB::get_instance<Control>(needs_enter[i]);
		if (ctrl) {
			ctrl->notification(Control::NOTIFICATION_MOUSE_ENTER);
			ctrl->emit_signal(SceneStringName(mouse_entered));
		}
	}

	gui.sending_mouse_enter_exit_notifications = false;
}

Window *Viewport::get_base_window() {
	ERR_READ_THREAD_GUARD_V(nullptr);
	ERR_FAIL_COND_V(!is_inside_tree(), nullptr);

	Viewport *v = this;
	Window *w = Object::cast_to<Window>(v);
	while (!w) {
		v = v->get_parent_viewport();
		w = Object::cast_to<Window>(v);
	}

	return w;
}

void Viewport::_gui_remove_focus_for_window(Node *p_window) {
	if (get_base_window() == p_window) {
		gui_release_focus();
	}
}

bool Viewport::_gui_control_has_focus(const Control *p_control, bool p_ignore_hidden_focus) {
	return (!p_ignore_hidden_focus || !gui.hide_focus) && gui.key_focus == p_control;
}

void Viewport::_gui_control_grab_focus(Control *p_control, bool p_hide_focus) {
	if (gui.key_focus && gui.key_focus == p_control) {
		// Only worry about the focus visibility change.
		if (p_hide_focus != gui.hide_focus && _can_hide_focus_state()) {
			gui.hide_focus = p_hide_focus;
			p_control->queue_redraw();
		}
		return;
	}

	get_tree()->call_group("_viewports", "_gui_remove_focus_for_window", get_base_window());
	_pointer2d_release_focus(); // One focus for the GUI and the 2D nodes.
	if (p_control->is_inside_tree() && p_control->get_viewport() == this) {
		gui.key_focus = p_control;
		if (_can_hide_focus_state()) {
			gui.hide_focus = p_hide_focus;
		}
		emit_signal(SNAME("gui_focus_changed"), p_control);
		p_control->notification(Control::NOTIFICATION_FOCUS_ENTER);
		p_control->queue_redraw();
	}
}

void Viewport::_gui_accept_event() {
	if (is_inside_tree()) {
		set_input_as_handled();
	}
}

void Viewport::_drop_mouse_focus() {
	Control *c = gui.mouse_focus;
	BitField<MouseButtonMask> mask = gui.mouse_focus_mask;
	gui.mouse_focus = nullptr;
	gui.mouse_focus_mask.clear();

	if (!c) {
		return;
	}

	for (int i = 0; i < 3; i++) {
		if ((int)mask & (1 << i)) {
			Ref<InputEventMouseButton> mb;
			mb.instantiate();
			mb->set_position(c->get_local_mouse_position());
			mb->set_global_position(c->get_local_mouse_position());
			mb->set_button_index(MouseButton(i + 1));
			mb->set_pressed(false);
			mb->set_device(InputEvent::DEVICE_ID_INTERNAL);
			c->_call_gui_input(mb);
		}
	}
}

void Viewport::_drop_physics_mouseover(bool p_paused_only) {
#ifndef PHYSICS_2D_DISABLED
	_cleanup_mouseover_colliders(true, p_paused_only);
#endif // PHYSICS_2D_DISABLED

#ifndef PHYSICS_3D_DISABLED
	if (physics_object_over.is_valid()) {
		CollisionObject3D *co = ObjectDB::get_instance<CollisionObject3D>(physics_object_over);
		if (co) {
			if (!co->is_inside_tree()) {
				physics_object_over = ObjectID();
				physics_object_capture = ObjectID();
			} else if (!(p_paused_only && co->can_process())) {
				co->_mouse_exit();
				physics_object_over = ObjectID();
				physics_object_capture = ObjectID();
			}
		}
	}
#endif // PHYSICS_3D_DISABLED
}

void Viewport::_gui_grab_click_focus(Control *p_control) {
	gui.mouse_click_grabber = p_control;
	callable_mp(this, &Viewport::_post_gui_grab_click_focus).call_deferred();
}

void Viewport::_post_gui_grab_click_focus() {
	Control *focus_grabber = gui.mouse_click_grabber;
	if (!focus_grabber) {
		// Redundant grab requests were made.
		return;
	}
	gui.mouse_click_grabber = nullptr;

	if (gui.mouse_focus) {
		if (gui.mouse_focus == focus_grabber) {
			return;
		}

		BitField<MouseButtonMask> mask = gui.mouse_focus_mask;
		Point2 click = gui.mouse_focus->get_global_transform_with_canvas().affine_inverse().xform(gui.last_mouse_pos);

		for (int i = 0; i < 3; i++) {
			if ((int)mask & (1 << i)) {
				Ref<InputEventMouseButton> mb;
				mb.instantiate();

				// Send unclick.

				mb->set_position(click);
				mb->set_button_index(MouseButton(i + 1));
				mb->set_pressed(false);
				mb->set_device(InputEvent::DEVICE_ID_INTERNAL);
				gui.mouse_focus->_call_gui_input(mb);
			}
		}

		gui.mouse_focus = focus_grabber;
		click = gui.mouse_focus->get_global_transform_with_canvas().affine_inverse().xform(gui.last_mouse_pos);

		for (int i = 0; i < 3; i++) {
			if ((int)mask & (1 << i)) {
				Ref<InputEventMouseButton> mb;
				mb.instantiate();

				// Send click.

				mb->set_position(click);
				mb->set_button_index(MouseButton(i + 1));
				mb->set_pressed(true);
				mb->set_device(InputEvent::DEVICE_ID_INTERNAL);
				callable_mp(gui.mouse_focus, &Control::_call_gui_input).call_deferred(mb);
			}
		}
	}
}

///////////////////////////////

void Viewport::_push_text_input(const String &p_text, bool p_emit_signal) {
	ERR_MAIN_THREAD_GUARD;
	if (gui.subwindow_focused) {
		gui.subwindow_focused->push_text_input(p_text);
		return;
	}
	if (!gui.key_focus) {
		return;
	}
	gui.key_focus->call(SNAME("_set_text"), p_text, p_emit_signal);
}

void Viewport::push_text_input(const String &p_text) {
	_push_text_input(p_text, false);
}

Viewport::SubWindowResize Viewport::_sub_window_get_resize_margin(Window *p_subwindow, const Point2 &p_point) {
	if (p_subwindow->get_flag(Window::FLAG_BORDERLESS) || p_subwindow->get_flag(Window::FLAG_RESIZE_DISABLED)) {
		return SUB_WINDOW_RESIZE_DISABLED;
	}

	Rect2i r = Rect2i(p_subwindow->get_position(), p_subwindow->get_size());

	int title_height = p_subwindow->theme_cache.title_height;

	r.position.y -= title_height;
	r.size.y += title_height;

	if (r.has_point(p_point)) {
		return SUB_WINDOW_RESIZE_DISABLED; // It's inside, so no resize.
	}

	int dist_x = p_point.x < r.position.x ? (p_point.x - r.position.x) : (p_point.x > (r.position.x + r.size.x) ? (p_point.x - (r.position.x + r.size.x)) : 0);
	int dist_y = p_point.y < r.position.y ? (p_point.y - r.position.y) : (p_point.y > (r.position.y + r.size.y) ? (p_point.y - (r.position.y + r.size.y)) : 0);

	int limit = p_subwindow->theme_cache.resize_margin;

	if (Math::abs(dist_x) > limit) {
		return SUB_WINDOW_RESIZE_DISABLED;
	}

	if (Math::abs(dist_y) > limit) {
		return SUB_WINDOW_RESIZE_DISABLED;
	}

	if (dist_x < 0 && dist_y < 0) {
		return SUB_WINDOW_RESIZE_TOP_LEFT;
	}

	if (dist_x == 0 && dist_y < 0) {
		return SUB_WINDOW_RESIZE_TOP;
	}

	if (dist_x > 0 && dist_y < 0) {
		return SUB_WINDOW_RESIZE_TOP_RIGHT;
	}

	if (dist_x < 0 && dist_y == 0) {
		return SUB_WINDOW_RESIZE_LEFT;
	}

	if (dist_x > 0 && dist_y == 0) {
		return SUB_WINDOW_RESIZE_RIGHT;
	}

	if (dist_x < 0 && dist_y > 0) {
		return SUB_WINDOW_RESIZE_BOTTOM_LEFT;
	}

	if (dist_x == 0 && dist_y > 0) {
		return SUB_WINDOW_RESIZE_BOTTOM;
	}

	if (dist_x > 0 && dist_y > 0) {
		return SUB_WINDOW_RESIZE_BOTTOM_RIGHT;
	}

	return SUB_WINDOW_RESIZE_DISABLED;
}

bool Viewport::_sub_windows_forward_input(const Ref<InputEvent> &p_event) {
	if (gui.subwindow_drag != SUB_WINDOW_DRAG_DISABLED) {
		ERR_FAIL_NULL_V(gui.currently_dragged_subwindow, false);

		Ref<InputEventMouseButton> mb = p_event;
		if (mb.is_valid() && !mb->is_pressed() && mb->get_button_index() == MouseButton::LEFT) {
			if (gui.subwindow_drag == SUB_WINDOW_DRAG_CLOSE) {
				if (gui.subwindow_drag_close_rect.has_point(mb->get_position())) {
					// Close window.
					gui.currently_dragged_subwindow->_event_callback(DisplayServerEnums::WINDOW_EVENT_CLOSE_REQUEST);
				}
			}
			gui.subwindow_drag = SUB_WINDOW_DRAG_DISABLED;
			if (gui.currently_dragged_subwindow != nullptr) { // May have been erased.
				_sub_window_update(gui.currently_dragged_subwindow);
				gui.currently_dragged_subwindow = nullptr;
			}
		}

		Ref<InputEventMouseMotion> mm = p_event;
		if (mm.is_valid()) {
			if (gui.subwindow_drag == SUB_WINDOW_DRAG_MOVE) {
				Vector2 diff = mm->get_position() - gui.subwindow_drag_from;
				Rect2i new_rect(gui.subwindow_drag_pos + diff, gui.currently_dragged_subwindow->get_size());

				if (gui.currently_dragged_subwindow->is_clamped_to_embedder()) {
					new_rect = gui.currently_dragged_subwindow->fit_rect_in_parent(new_rect, get_visible_rect());
				}

				gui.currently_dragged_subwindow->_rect_changed_callback(new_rect);

				if (DisplayServer::get_singleton()->has_feature(DisplayServerEnums::FEATURE_CURSOR_SHAPE)) {
					DisplayServer::get_singleton()->cursor_set_shape(DisplayServerEnums::CURSOR_MOVE);
				}
			}
			if (gui.subwindow_drag == SUB_WINDOW_DRAG_CLOSE) {
				gui.subwindow_drag_close_inside = gui.subwindow_drag_close_rect.has_point(mm->get_position());
			}
			if (gui.subwindow_drag == SUB_WINDOW_DRAG_RESIZE) {
				Vector2i diff = mm->get_position() - gui.subwindow_drag_from;
				Size2i min_size = gui.currently_dragged_subwindow->get_min_size();
				Size2i min_size_clamped = gui.currently_dragged_subwindow->get_clamped_minimum_size();

				min_size_clamped = min_size_clamped.maxi(1);

				Rect2i r = gui.subwindow_resize_from_rect;

				Size2i limit = r.size - min_size_clamped;

				switch (gui.subwindow_resize_mode) {
					case SUB_WINDOW_RESIZE_TOP_LEFT: {
						diff.x = MIN(diff.x, limit.x);
						diff.y = MIN(diff.y, limit.y);
						r.position += diff;
						r.size -= diff;
					} break;
					case SUB_WINDOW_RESIZE_TOP: {
						diff.x = 0;
						diff.y = MIN(diff.y, limit.y);
						r.position += diff;
						r.size -= diff;
					} break;
					case SUB_WINDOW_RESIZE_TOP_RIGHT: {
						diff.x = MAX(diff.x, -limit.x);
						diff.y = MIN(diff.y, limit.y);
						r.position.y += diff.y;
						r.size.y -= diff.y;
						r.size.x += diff.x;
					} break;
					case SUB_WINDOW_RESIZE_LEFT: {
						diff.x = MIN(diff.x, limit.x);
						diff.y = 0;
						r.position += diff;
						r.size -= diff;

					} break;
					case SUB_WINDOW_RESIZE_RIGHT: {
						diff.x = MAX(diff.x, -limit.x);
						r.size.x += diff.x;
					} break;
					case SUB_WINDOW_RESIZE_BOTTOM_LEFT: {
						diff.x = MIN(diff.x, limit.x);
						diff.y = MAX(diff.y, -limit.y);
						r.position.x += diff.x;
						r.size.x -= diff.x;
						r.size.y += diff.y;

					} break;
					case SUB_WINDOW_RESIZE_BOTTOM: {
						diff.y = MAX(diff.y, -limit.y);
						r.size.y += diff.y;
					} break;
					case SUB_WINDOW_RESIZE_BOTTOM_RIGHT: {
						diff.x = MAX(diff.x, -limit.x);
						diff.y = MAX(diff.y, -limit.y);
						r.size += diff;

					} break;
					default: {
					}
				}

				Size2i max_size = gui.currently_dragged_subwindow->get_max_size();
				if ((max_size.x > 0 || max_size.y > 0) && (max_size.x >= min_size.x && max_size.y >= min_size.y)) {
					max_size = max_size.maxi(1);

					if (r.size.x > max_size.x) {
						r.size.x = max_size.x;
					}
					if (r.size.y > max_size.y) {
						r.size.y = max_size.y;
					}
				}

				gui.currently_dragged_subwindow->_rect_changed_callback(r);
			}

			if (gui.currently_dragged_subwindow) { // May have been erased.
				_sub_window_update(gui.currently_dragged_subwindow);
			}
		}

		return true; // Handled.
	}
	Ref<InputEventMouseButton> mb = p_event;
	// If the event is a mouse button, we need to check whether another window was clicked.

	if (mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MouseButton::LEFT) {
		Window *click_on_window = nullptr;
		for (int i = gui.sub_windows.size() - 1; i >= 0; i--) {
			SubWindow sw = gui.sub_windows.write[i];

			// Clicked inside window?

			Rect2i r = Rect2i(sw.window->get_position(), sw.window->get_size());

			if (!sw.window->get_flag(Window::FLAG_BORDERLESS)) {
				// Check top bar.
				int title_height = sw.window->theme_cache.title_height;
				Rect2i title_bar = r;
				title_bar.position.y -= title_height;
				title_bar.size.y = title_height;

				if (title_bar.size.y > 0 && title_bar.has_point(mb->get_position())) {
					click_on_window = sw.window;

					int close_h_ofs = sw.window->theme_cache.close_h_offset;
					int close_v_ofs = sw.window->theme_cache.close_v_offset;
					bool pressed = gui.subwindow_focused == sw.window && gui.subwindow_drag == SUB_WINDOW_DRAG_CLOSE && gui.subwindow_drag_close_inside;
					Ref<Texture2D> close_icon = pressed ? sw.window->theme_cache.close_pressed : sw.window->theme_cache.close;

					Rect2 close_rect;
					close_rect.position = Vector2(r.position.x + r.size.x - close_h_ofs, r.position.y - close_v_ofs);
					close_rect.size = close_icon->get_size();

					if (gui.subwindow_focused != sw.window) {
						// Refocus.
						_sub_window_grab_focus(sw.window);
					}

					if (close_rect.has_point(mb->get_position())) {
						gui.subwindow_drag = SUB_WINDOW_DRAG_CLOSE;
						gui.subwindow_drag_close_inside = true; // Starts inside.
						gui.subwindow_drag_close_rect = close_rect;
					} else {
						gui.subwindow_drag = SUB_WINDOW_DRAG_MOVE;
					}

					gui.subwindow_drag_from = mb->get_position();
					gui.subwindow_drag_pos = sw.window->get_position();

					_sub_window_update(sw.window);
				} else {
					gui.subwindow_resize_mode = _sub_window_get_resize_margin(sw.window, mb->get_position());
					if (gui.subwindow_resize_mode != SUB_WINDOW_RESIZE_DISABLED) {
						if (gui.subwindow_focused != sw.window) {
							// Refocus.
							_sub_window_grab_focus(sw.window);
						}

						gui.subwindow_resize_from_rect = r;
						gui.subwindow_drag_from = mb->get_position();
						gui.subwindow_drag = SUB_WINDOW_DRAG_RESIZE;
						click_on_window = sw.window;
					}
				}
			}
			if (!click_on_window && r.has_point(mb->get_position())) {
				// Clicked, see if it needs to fetch focus.
				if (gui.subwindow_focused != sw.window) {
					// Refocus.
					_sub_window_grab_focus(sw.window);
				}

				click_on_window = sw.window;
			}

			if (click_on_window) {
				break;
			}
		}

		gui.currently_dragged_subwindow = click_on_window;

		if (!click_on_window && gui.subwindow_focused) {
			// No window found and clicked, remove focus.
			_sub_window_grab_focus(nullptr);
		}
	}

	if (gui.subwindow_focused) {
		Ref<InputEventMouseMotion> mm = p_event;
		if (mm.is_valid()) {
			SubWindowResize resize = _sub_window_get_resize_margin(gui.subwindow_focused, mm->get_position());
			if (resize != SUB_WINDOW_RESIZE_DISABLED) {
				DisplayServerEnums::CursorShape shapes[SUB_WINDOW_RESIZE_MAX] = {
					DisplayServerEnums::CURSOR_ARROW,
					DisplayServerEnums::CURSOR_FDIAGSIZE,
					DisplayServerEnums::CURSOR_VSIZE,
					DisplayServerEnums::CURSOR_BDIAGSIZE,
					DisplayServerEnums::CURSOR_HSIZE,
					DisplayServerEnums::CURSOR_HSIZE,
					DisplayServerEnums::CURSOR_BDIAGSIZE,
					DisplayServerEnums::CURSOR_VSIZE,
					DisplayServerEnums::CURSOR_FDIAGSIZE
				};

				if (DisplayServer::get_singleton()->has_feature(DisplayServerEnums::FEATURE_CURSOR_SHAPE)) {
					DisplayServer::get_singleton()->cursor_set_shape(shapes[resize]);
				}

				return true; // Reserved for showing the resize cursor.
			}
		}
	}

	if (gui.subwindow_drag != SUB_WINDOW_DRAG_DISABLED) {
		return true; // Dragging, don't pass the event.
	}

	if (!gui.subwindow_focused) {
		// No window focus, check for unfocusable windows under the cursor.
		Ref<InputEventMouse> me = p_event;
		if (me.is_valid()) {
			for (int i = gui.sub_windows.size() - 1; i >= 0; i--) {
				const SubWindow &sw = gui.sub_windows[i];
				if (!sw.window->get_flag(Window::FLAG_NO_FOCUS) || sw.window->get_flag(Window::FLAG_MOUSE_PASSTHROUGH)) {
					continue;
				}
				Rect2i r = Rect2i(sw.window->get_position(), sw.window->get_size());
				if (r.has_point(me->get_position())) {
					Transform2D window_ofs;
					window_ofs.set_origin(-sw.window->get_position());
					Ref<InputEvent> ev = p_event->xformed_by(window_ofs);
					sw.window->_window_input(ev);
					return true;
				}
			}
		}
		return false;
	}

	Transform2D window_ofs;
	window_ofs.set_origin(-gui.subwindow_focused->get_position());

	Ref<InputEvent> ev = p_event->xformed_by(window_ofs);

	gui.subwindow_focused->_window_input(ev);

	return true;
}

void Viewport::_window_start_drag(Window *p_window) {
	int index = _sub_window_find(p_window);
	ERR_FAIL_COND(index == -1);

	SubWindow sw = gui.sub_windows.write[index];

	if (gui.subwindow_focused != sw.window) {
		// Refocus.
		_sub_window_grab_focus(sw.window);
	}

	gui.subwindow_drag = SUB_WINDOW_DRAG_MOVE;
	gui.subwindow_drag_from = get_mouse_position();
	gui.subwindow_drag_pos = sw.window->get_position();
	gui.currently_dragged_subwindow = sw.window;

	_sub_window_update(sw.window);
}

void Viewport::_window_start_resize(SubWindowResize p_edge, Window *p_window) {
	int index = _sub_window_find(p_window);
	ERR_FAIL_COND(index == -1);

	SubWindow sw = gui.sub_windows.write[index];
	Rect2i r = Rect2i(sw.window->get_position(), sw.window->get_size());

	if (gui.subwindow_focused != sw.window) {
		// Refocus.
		_sub_window_grab_focus(sw.window);
	}

	gui.subwindow_drag = SUB_WINDOW_DRAG_RESIZE;
	gui.subwindow_resize_mode = p_edge;
	gui.subwindow_resize_from_rect = r;
	gui.subwindow_drag_from = get_mouse_position();
	gui.subwindow_drag_pos = sw.window->get_position();
	gui.currently_dragged_subwindow = sw.window;

	_sub_window_update(sw.window);
}

void Viewport::_update_mouse_over(const Ref<InputEventMouse> &p_mm) {
	// Update gui.mouse_over and gui.subwindow_over in all Viewports.
	// Send necessary mouse_enter/mouse_exit signals and the MOUSE_ENTER/MOUSE_EXIT notifications for every Viewport in the SceneTree.

	if (is_attached_in_viewport()) {
		// Execute this function only, when it is processed by a native Window or a SubViewport, that has no SubViewportContainer as parent.
		return;
	}

	if (get_tree()->get_root()->is_embedding_subwindows() || is_sub_viewport()) {
		// Use embedder logic for calculating mouse position.
		_update_mouse_over(p_mm->get_position());
	} else {
		// Native Window: Use DisplayServer logic for calculating mouse position.
		Window *receiving_window = get_tree()->get_root()->gui.windowmanager_window_over;
		if (!receiving_window) {
			return;
		}
		if (receiving_window->get_window_id() != p_mm->get_window_id()) {
			Vector2 pos = DisplayServer::get_singleton()->mouse_get_position() - receiving_window->get_position();
			pos = receiving_window->get_final_transform().affine_inverse().xform(pos);
			receiving_window->_update_mouse_over(pos);
		} else {
			receiving_window->_update_mouse_over(p_mm->get_position());
		}
	}
}

void Viewport::_update_mouse_over(Vector2 p_pos) {
	gui.last_mouse_pos = p_pos; // Necessary, because mouse cursor can be over Viewports that are not reached by the InputEvent.
	// Look for embedded windows at mouse position.
	if (is_embedding_subwindows()) {
		for (int i = gui.sub_windows.size() - 1; i >= 0; i--) {
			Window *sw = gui.sub_windows[i].window;
			Rect2 swrect = Rect2(sw->get_position(), sw->get_size());
			Rect2 swrect_border = swrect;

			if (!sw->get_flag(Window::FLAG_BORDERLESS)) {
				int title_height = sw->theme_cache.title_height;
				int margin = sw->theme_cache.resize_margin;
				swrect_border.position.y -= title_height + margin;
				swrect_border.size.y += title_height + margin * 2;
				swrect_border.position.x -= margin;
				swrect_border.size.x += margin * 2;
			}

			if (swrect_border.has_point(p_pos)) {
				_pointer2d_set_hover(nullptr);
				if (gui.mouse_over.is_valid()) {
					_drop_mouse_over();
				} else if (!gui.subwindow_over) {
					_drop_physics_mouseover();
				}
				if (swrect.has_point(p_pos)) {
					if (sw != gui.subwindow_over) {
						if (gui.subwindow_over) {
							gui.subwindow_over->_mouse_leave_viewport();
						}
						gui.subwindow_over = sw;
					}
					if (!sw->is_input_disabled()) {
						sw->_update_mouse_over(sw->get_final_transform().affine_inverse().xform(p_pos - sw->get_position()));
					}
				} else {
					if (gui.subwindow_over) {
						gui.subwindow_over->_mouse_leave_viewport();
						gui.subwindow_over = nullptr;
					}
				}
				return;
			}
		}

		if (gui.subwindow_over) {
			// Take care of moving mouse out of any embedded Window.
			gui.subwindow_over->_mouse_leave_viewport();
			gui.subwindow_over = nullptr;
		}
	}

	// Look for Controls at mouse position, and Node2Ds that take pointer input: only the one drawn on top is hovered.
	Control *over = nullptr;
	Node2D *over_node_2d = _pointer2d_resolve(p_pos, over);
	if (!over_node_2d) {
		_pointer2d_set_hover(nullptr); // Exits before a Control's enter.
	}
	ObjectID over_id = over ? over->get_instance_id() : ObjectID();
	get_section_root_viewport()->gui.target_control = over;
	bool notify_embedded_viewports = false;
	if (over_id != gui.mouse_over || (!over && !gui.mouse_over_hierarchy.is_empty())) {
		// Find the common ancestor of `gui.mouse_over` and `over`.
		Control *common_ancestor = nullptr;
		LocalVector<ObjectID> over_ancestors;

		if (over) {
			// Get all ancestors that the mouse is currently over and need an enter signal.
			CanvasItem *ancestor = over;
			while (ancestor) {
				Control *ancestor_control = Object::cast_to<Control>(ancestor);
				if (ancestor_control) {
					if (ancestor_control->get_mouse_filter_with_override() != Control::MOUSE_FILTER_IGNORE) {
						int found = gui.mouse_over_hierarchy.find(ancestor_control->get_instance_id());
						if (found >= 0) {
							common_ancestor = ObjectDB::get_instance<Control>(gui.mouse_over_hierarchy[found]);
							break;
						}
						over_ancestors.push_back(ancestor_control->get_instance_id());
					}
					if (ancestor_control->get_mouse_filter_with_override() == Control::MOUSE_FILTER_STOP) {
						// MOUSE_FILTER_STOP breaks the propagation chain.
						break;
					}
				}
				if (ancestor->is_set_as_top_level()) {
					// Top level breaks the propagation chain.
					break;
				}
				ancestor = ancestor->get_parent_item();
			}
		}

		if (gui.mouse_over.is_valid() || !gui.mouse_over_hierarchy.is_empty()) {
			// Send Mouse Exit Self and Mouse Exit notifications.
			_drop_mouse_over(common_ancestor);
		} else {
			_drop_physics_mouseover();
		}

		if (over) {
			gui.mouse_over = over_id;
			gui.mouse_over_hierarchy.reserve(gui.mouse_over_hierarchy.size() + over_ancestors.size());

			gui.sending_mouse_enter_exit_notifications = true;

			// Send Mouse Enter notifications to parents first.
			for (int i = (int)over_ancestors.size() - 1; i >= 0; i--) {
				Control *ctrl = ObjectDB::get_instance<Control>(over_ancestors[i]);
				if (ctrl) {
					gui.mouse_over_hierarchy.push_back(over_ancestors[i]);
					ctrl->notification(Control::NOTIFICATION_MOUSE_ENTER);
					ctrl->emit_signal(SceneStringName(mouse_entered));
				}
			}

			// Send Mouse Enter Self notification.
			CanvasItem *ctrl = ObjectDB::get_instance<CanvasItem>(gui.mouse_over);
			if (ctrl) {
				ctrl->notification(Control::NOTIFICATION_MOUSE_ENTER_SELF);
			}

			gui.sending_mouse_enter_exit_notifications = false;

			notify_embedded_viewports = true;
		}
	}

	if (over_node_2d) {
		_pointer2d_set_hover(over_node_2d); // Enters after the Control's exit.
	}
	_pointer2d_update_drop(over_node_2d, p_pos);

	if (over) {
		SubViewportContainer *c = Object::cast_to<SubViewportContainer>(over);
		if (!c) {
			return;
		}
		Vector2 pos = c->get_global_transform_with_canvas().affine_inverse().xform(p_pos);
		if (c->is_stretch_enabled()) {
			pos /= c->get_stretch_shrink();
		}

		for (int i = 0; i < c->get_child_count(); i++) {
			SubViewport *v = Object::cast_to<SubViewport>(c->get_child(i));
			if (!v || v->is_input_disabled()) {
				continue;
			}
			if (notify_embedded_viewports) {
				v->notification(NOTIFICATION_VP_MOUSE_ENTER);
			}
			v->_update_mouse_over(v->get_final_transform().affine_inverse().xform(pos));
		}

		Viewport *section_root = get_section_root_viewport();
		if (section_root && c->is_mouse_target_enabled()) {
			// Evaluating `mouse_target` and adjusting target_control needs to happen
			// after `_update_mouse_over` in the SubViewports, because otherwise physics picking
			// would not work inside SubViewports.
			section_root->gui.target_control = over;
		}
	}
}

void Viewport::_mouse_leave_viewport() {
	if (!is_inside_tree() || is_input_disabled()) {
		return;
	}
	if (gui.subwindow_over) {
		gui.subwindow_over->_mouse_leave_viewport();
		gui.subwindow_over = nullptr;
	} else if (gui.mouse_over.is_valid()) {
		_drop_mouse_over();
	}
	_pointer2d_set_hover(nullptr);
	notification(NOTIFICATION_VP_MOUSE_EXIT);
}

void Viewport::_drop_mouse_over(Control *p_until_control) {
	if (gui.sending_mouse_enter_exit_notifications) {
		// If notifications are already being sent, defer call.
		callable_mp(this, &Viewport::_drop_mouse_over).call_deferred(p_until_control);
		return;
	}

	_gui_cancel_tooltip();
	SubViewportContainer *c = ObjectDB::get_instance<SubViewportContainer>(gui.mouse_over);
	if (c) {
		for (int i = 0; i < c->get_child_count(); i++) {
			SubViewport *v = Object::cast_to<SubViewport>(c->get_child(i));
			if (!v) {
				continue;
			}
			v->_mouse_leave_viewport();
		}
	}

	gui.sending_mouse_enter_exit_notifications = true;
	CanvasItem *over = ObjectDB::get_instance<CanvasItem>(gui.mouse_over);
	if (over && over->is_inside_tree()) {
		over->notification(Control::NOTIFICATION_MOUSE_EXIT_SELF);
	}
	Viewport *section_root = get_section_root_viewport();
	if (section_root && section_root->gui.target_control == over) {
		section_root->gui.target_control = nullptr;
	}
	gui.mouse_over = ObjectID();

	// Send Mouse Exit notifications to children first. Don't send to p_until_control or above.
	int notification_until = p_until_control ? gui.mouse_over_hierarchy.find(p_until_control->get_instance_id()) + 1 : 0;
	for (int i = gui.mouse_over_hierarchy.size() - 1; i >= notification_until; i--) {
		Control *ctrl = ObjectDB::get_instance<Control>(gui.mouse_over_hierarchy[i]);
		if (ctrl && ctrl->is_inside_tree()) {
			ctrl->notification(Control::NOTIFICATION_MOUSE_EXIT);
			ctrl->emit_signal(SceneStringName(mouse_exited));
		}
	}
	gui.mouse_over_hierarchy.resize(notification_until);
	gui.sending_mouse_enter_exit_notifications = false;
}

void Viewport::push_input(RequiredParam<InputEvent> p_event, bool p_local_coords) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_COND(!is_inside_tree());
	EXTRACT_PARAM_OR_FAIL(event, p_event);

	if (disable_input || disable_input_override) {
		return;
	}

	if (Engine::get_singleton()->is_editor_hint() && get_tree()->get_edited_scene_root() && get_tree()->get_edited_scene_root()->is_ancestor_of(this)) {
		return;
	}

	pointer2d.event_serial++; // Pointer targets that keep still for a few events go into the spatial index.

	local_input_handled = false;
	if (!handle_input_locally) {
		Viewport *vp = this;
		while (true) {
			if (Object::cast_to<Window>(vp) || !vp->get_parent()) {
				break;
			}
			vp = vp->get_parent()->get_viewport();
		}
		vp->local_input_handled = false;
	}

	Ref<InputEvent> ev;
	if (!p_local_coords) {
		ev = _make_input_local(event);
	} else {
		ev = event;
	}

	Ref<InputEventMouse> me = ev;
	if (me.is_valid()) {
		_update_mouse_over(me);
	}

	if (is_embedding_subwindows() && _sub_windows_forward_input(ev)) {
		set_input_as_handled();
		return;
	}

	if (!_can_consume_input_events()) {
		return;
	}

	if (!is_input_handled()) {
		ERR_FAIL_COND(!is_inside_tree());
		get_tree()->_call_input_pause(input_group, SceneTree::CALL_INPUT_TYPE_INPUT, ev, this); //not a bug, must happen before GUI, order is _input -> gui input -> _unhandled input
	}

	// Node2Ds that take pointer input go first, when they are on top of the Control under the pointer.
	bool taken_by_node_2d = _pointer2d_input_event(ev, is_input_handled());
	if (!taken_by_node_2d && !is_input_handled() && pointer2d.focus_node.is_valid()) {
		taken_by_node_2d = _pointer2d_focus_input(ev);
	}

	if (!is_input_handled() && !taken_by_node_2d) {
		ERR_FAIL_COND(!is_inside_tree());
		_gui_input_event(ev);
	} else {
		// Cleanup internal GUI state after accepting event during _input().
		_gui_cleanup_internal_state(ev);
	}

	if (!is_input_handled()) {
		_push_unhandled_input_internal(ev);
	}

	event_count++;
}

#ifndef DISABLE_DEPRECATED
void Viewport::push_unhandled_input(RequiredParam<InputEvent> p_event, bool p_local_coords) {
	ERR_MAIN_THREAD_GUARD;
	WARN_DEPRECATED_MSG(R"*(The "push_unhandled_input()" method is deprecated, use "push_input()" instead.)*");
	ERR_FAIL_COND(!is_inside_tree());
	EXTRACT_PARAM_OR_FAIL(event, p_event);

	local_input_handled = false;

	if (disable_input || disable_input_override || !_can_consume_input_events()) {
		return;
	}

	if (Engine::get_singleton()->is_editor_hint() && get_tree()->get_edited_scene_root() && get_tree()->get_edited_scene_root()->is_ancestor_of(this)) {
		return;
	}

	Ref<InputEvent> ev;
	if (!p_local_coords) {
		ev = _make_input_local(event);
	} else {
		ev = event;
	}

	_push_unhandled_input_internal(ev);
}
#endif // DISABLE_DEPRECATED

void Viewport::_push_shortcut_input_internal(const Ref<InputEvent> &p_event) {
	if (Object::cast_to<InputEventKey>(*p_event) == nullptr && Object::cast_to<InputEventShortcut>(*p_event) == nullptr && Object::cast_to<InputEventJoypadButton>(*p_event) == nullptr) {
		return;
	}
	ERR_FAIL_COND(!is_inside_tree());
	get_tree()->_call_input_pause(shortcut_input_group, SceneTree::CALL_INPUT_TYPE_SHORTCUT_INPUT, p_event, this);

	// Only InputEventKey needs to be propagated, since it's a per-window event.
	if (!propagate_shortcuts_to_parent || Object::cast_to<InputEventKey>(*p_event) == nullptr || is_input_handled()) {
		return;
	}

	Viewport *parent_viewport = get_parent_viewport();
	if (!parent_viewport) {
		return;
	}
	if (parent_viewport->disable_input || parent_viewport->disable_input_override) {
		return;
	}
	if (Engine::get_singleton()->is_editor_hint() && get_tree()->get_edited_scene_root() && get_tree()->get_edited_scene_root()->is_ancestor_of(parent_viewport)) {
		return;
	}
	if (!parent_viewport->handle_input_locally || parent_viewport->is_embedding_subwindows()) {
		return;
	}
	if (!parent_viewport->_can_consume_input_events()) {
		return;
	}

	parent_viewport->local_input_handled = false;
	parent_viewport->shortcut_use_focus_owner = false;
	parent_viewport->_push_shortcut_input_internal(p_event);
	parent_viewport->shortcut_use_focus_owner = true;
	if (parent_viewport->is_input_handled()) {
		set_input_as_handled();
	}
}

void Viewport::_push_unhandled_input_internal(const Ref<InputEvent> &p_event) {
	// Shortcut Input.
	_push_shortcut_input_internal(p_event);

	// Unhandled key Input - Used for performance reasons - This is called a lot less than _unhandled_input since it ignores MouseMotion, and to handle Unicode input with Alt / Ctrl modifiers after handling shortcuts.
	if (!is_input_handled() && (Object::cast_to<InputEventKey>(*p_event) != nullptr)) {
		ERR_FAIL_COND(!is_inside_tree());
		get_tree()->_call_input_pause(unhandled_key_input_group, SceneTree::CALL_INPUT_TYPE_UNHANDLED_KEY_INPUT, p_event, this);
	}

	// Unhandled Input.
	if (!is_input_handled()) {
		ERR_FAIL_COND(!is_inside_tree());
		get_tree()->_call_input_pause(unhandled_input_group, SceneTree::CALL_INPUT_TYPE_UNHANDLED_INPUT, p_event, this);
	}

#if !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)
	if (physics_object_picking && !is_input_handled()) {
		if (Input::get_singleton()->get_mouse_mode() != Input::MouseMode::MOUSE_MODE_CAPTURED &&
				(Object::cast_to<InputEventMouse>(*p_event) ||
						Object::cast_to<InputEventScreenDrag>(*p_event) ||
						Object::cast_to<InputEventScreenTouch>(*p_event)

								)) {
			physics_picking_events.push_back(p_event);
			set_input_as_handled();
		}
	}
#endif // !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)
}

void Viewport::notify_mouse_entered() {
	if (gui.mouse_in_viewport) {
		WARN_PRINT_ED("The Viewport was previously notified that the mouse is in its area. There is no need to notify it at this time.");
		return;
	}
	notification(NOTIFICATION_VP_MOUSE_ENTER);
}

void Viewport::notify_mouse_exited() {
	if (!gui.mouse_in_viewport) {
		WARN_PRINT_ED("The Viewport was previously notified that the mouse has left its area. There is no need to notify it at this time.");
		return;
	}
	_mouse_leave_viewport();
}

#if !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)
void Viewport::set_physics_object_picking(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	physics_object_picking = p_enable;
	if (physics_object_picking) {
		add_to_group("_picking_viewports");
	} else {
		physics_picking_events.clear();
		if (is_in_group("_picking_viewports")) {
			remove_from_group("_picking_viewports");
		}
	}
}

bool Viewport::get_physics_object_picking() {
	ERR_READ_THREAD_GUARD_V(false);
	return physics_object_picking;
}

void Viewport::set_physics_object_picking_sort(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	physics_object_picking_sort = p_enable;
}

bool Viewport::get_physics_object_picking_sort() {
	ERR_READ_THREAD_GUARD_V(false);
	return physics_object_picking_sort;
}

void Viewport::set_physics_object_picking_first_only(bool p_enable) {
	physics_object_picking_first_only = p_enable;
}

bool Viewport::get_physics_object_picking_first_only() {
	return physics_object_picking_first_only;
}
#endif // !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)

Vector2 Viewport::get_camera_coords(const Vector2 &p_viewport_coords) const {
	ERR_READ_THREAD_GUARD_V(Vector2());
	Transform2D xf = stretch_transform * global_canvas_transform;
	return xf.xform(p_viewport_coords);
}

Vector2 Viewport::get_camera_rect_size() const {
	ERR_READ_THREAD_GUARD_V(Vector2());
	return size;
}

void Viewport::set_disable_input(bool p_disable) {
	ERR_MAIN_THREAD_GUARD;
	if (p_disable == disable_input) {
		return;
	}
	if (p_disable && !disable_input_override) {
		_drop_mouse_focus();
		_mouse_leave_viewport();
		_gui_cancel_tooltip();
	}
	disable_input = p_disable;
}

bool Viewport::is_input_disabled() const {
	ERR_READ_THREAD_GUARD_V(false);
	return disable_input;
}

void Viewport::set_disable_input_override(bool p_disable) {
	ERR_MAIN_THREAD_GUARD;
	if (p_disable == disable_input_override) {
		return;
	}
	if (p_disable && !disable_input) {
		_drop_mouse_focus();
		_mouse_leave_viewport();
		_gui_cancel_tooltip();
	}
	disable_input_override = p_disable;
}

String Viewport::gui_get_drag_description() const {
	ERR_READ_THREAD_GUARD_V(String());
	if (get_section_root_viewport()->gui.drag_description.is_empty()) {
		return RTR("Drag-and-drop data");
	} else {
		return get_section_root_viewport()->gui.drag_description;
	}
}

void Viewport::gui_set_drag_description(const String &p_description) {
	gui.drag_description = p_description;
}

Variant Viewport::gui_get_drag_data() const {
	ERR_READ_THREAD_GUARD_V(Variant());
	return get_section_root_viewport()->gui.drag_data;
}

PackedStringArray Viewport::get_configuration_warnings() const {
	ERR_MAIN_THREAD_GUARD_V(PackedStringArray());
	PackedStringArray warnings = Node::get_configuration_warnings();

	if (size.x <= 1 || size.y <= 1) {
		warnings.push_back(RTR("The Viewport size must be greater than or equal to 2 pixels on both dimensions to render anything."));
	}
	return warnings;
}

void Viewport::gui_reset_canvas_sort_index() {
	ERR_MAIN_THREAD_GUARD;
	gui.canvas_sort_index = 0;
}

int Viewport::gui_get_canvas_sort_index() {
	ERR_MAIN_THREAD_GUARD_V(0);
	return gui.canvas_sort_index++;
}

void Viewport::gui_release_focus() {
	ERR_MAIN_THREAD_GUARD;
	if (gui.key_focus) {
		Control *f = gui.key_focus;
		gui.key_focus = nullptr;
		f->notification(Control::NOTIFICATION_FOCUS_EXIT, true);
		f->queue_redraw();
	}
}

Control *Viewport::gui_get_focus_owner() const {
	ERR_READ_THREAD_GUARD_V(nullptr);
	return gui.key_focus;
}

Control *Viewport::gui_get_hovered_control() const {
	ERR_READ_THREAD_GUARD_V(nullptr);
	return ObjectDB::get_instance<Control>(gui.mouse_over);
}

void Viewport::set_msaa_2d(MSAA p_msaa) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_msaa, MSAA_MAX);
	if (msaa_2d == p_msaa) {
		return;
	}
	msaa_2d = p_msaa;
	RS::get_singleton()->viewport_set_msaa_2d(viewport, RSE::ViewportMSAA(p_msaa));
}

Viewport::MSAA Viewport::get_msaa_2d() const {
	ERR_READ_THREAD_GUARD_V(MSAA_DISABLED);
	return msaa_2d;
}

void Viewport::set_msaa_3d(MSAA p_msaa) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_msaa, MSAA_MAX);
	if (msaa_3d == p_msaa) {
		return;
	}
	msaa_3d = p_msaa;
	RS::get_singleton()->viewport_set_msaa_3d(viewport, RSE::ViewportMSAA(p_msaa));
}

Viewport::MSAA Viewport::get_msaa_3d() const {
	ERR_READ_THREAD_GUARD_V(MSAA_DISABLED);
	return msaa_3d;
}

void Viewport::set_screen_space_aa(ScreenSpaceAA p_screen_space_aa) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_screen_space_aa, SCREEN_SPACE_AA_MAX);
	if (screen_space_aa == p_screen_space_aa) {
		return;
	}
	screen_space_aa = p_screen_space_aa;
	RS::get_singleton()->viewport_set_screen_space_aa(viewport, RSE::ViewportScreenSpaceAA(p_screen_space_aa));
}

Viewport::ScreenSpaceAA Viewport::get_screen_space_aa() const {
	ERR_READ_THREAD_GUARD_V(SCREEN_SPACE_AA_DISABLED);
	return screen_space_aa;
}

void Viewport::set_raytracing_quality(RaytracingFeature p_feature, RaytracingQuality p_quality) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_feature, RAYTRACING_FEATURE_MAX);
	ERR_FAIL_INDEX(p_quality, RAYTRACING_QUALITY_MAX);
	if (raytracing_quality[p_feature] == p_quality) {
		return;
	}
	raytracing_quality[p_feature] = p_quality;
	RS::get_singleton()->viewport_set_raytracing_quality(viewport, RSE::ViewportRaytracingFeature(p_feature), RSE::ViewportRaytracingQuality(p_quality));
}

Viewport::RaytracingQuality Viewport::get_raytracing_quality(RaytracingFeature p_feature) const {
	ERR_READ_THREAD_GUARD_V(RAYTRACING_QUALITY_OFF);
	ERR_FAIL_INDEX_V(p_feature, RAYTRACING_FEATURE_MAX, RAYTRACING_QUALITY_OFF);
	return raytracing_quality[p_feature];
}

bool Viewport::is_raytracing_supported() const {
	return RS::get_singleton()->is_raytracing_supported();
}

void Viewport::set_shadow_clipmap_quality(ShadowClipmapQuality p_quality) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_quality, SHADOW_CLIPMAP_QUALITY_MAX);
	if (shadow_clipmap_quality == p_quality) {
		return;
	}
	shadow_clipmap_quality = p_quality;
	RS::get_singleton()->viewport_set_shadow_clipmap_quality(viewport, RSE::ViewportShadowClipmapQuality(p_quality));
}

Viewport::ShadowClipmapQuality Viewport::get_shadow_clipmap_quality() const {
	ERR_READ_THREAD_GUARD_V(SHADOW_CLIPMAP_QUALITY_OFF);
	return shadow_clipmap_quality;
}

bool Viewport::is_shadow_clipmap_supported() const {
	return RS::get_singleton()->is_shadow_clipmap_supported();
}

void Viewport::set_use_taa(bool p_use_taa) {
	ERR_MAIN_THREAD_GUARD;
	if (use_taa == p_use_taa) {
		return;
	}
	use_taa = p_use_taa;
	RS::get_singleton()->viewport_set_use_taa(viewport, p_use_taa);
}

bool Viewport::is_using_taa() const {
	ERR_READ_THREAD_GUARD_V(false);
	return use_taa;
}

void Viewport::set_use_debanding(bool p_use_debanding) {
	ERR_MAIN_THREAD_GUARD;
	if (use_debanding == p_use_debanding) {
		return;
	}
	use_debanding = p_use_debanding;
	RS::get_singleton()->viewport_set_use_debanding(viewport, p_use_debanding);
}

bool Viewport::is_using_debanding() const {
	ERR_READ_THREAD_GUARD_V(false);
	return use_debanding;
}

void Viewport::set_gpu_driven_enabled(bool p_enabled) {
	ERR_MAIN_THREAD_GUARD;
	gpu_driven_enabled = p_enabled;
	RS::get_singleton()->viewport_set_gpu_driven(viewport, gpu_driven_enabled, RSE::ViewportGPUDrivenQuality(gpu_driven_quality));
}

bool Viewport::is_gpu_driven_enabled() const {
	ERR_READ_THREAD_GUARD_V(false);
	return gpu_driven_enabled;
}

void Viewport::set_gpu_driven_quality(GPUDrivenQuality p_quality) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_quality, GPU_DRIVEN_QUALITY_MAX);
	gpu_driven_quality = p_quality;
	RS::get_singleton()->viewport_set_gpu_driven(viewport, gpu_driven_enabled, RSE::ViewportGPUDrivenQuality(gpu_driven_quality));
}

Viewport::GPUDrivenQuality Viewport::get_gpu_driven_quality() const {
	ERR_READ_THREAD_GUARD_V(GPU_DRIVEN_QUALITY_OCCLUSION);
	return GPUDrivenQuality(gpu_driven_quality);
}

void Viewport::set_virtual_geometry_enabled(bool p_enabled) {
	ERR_MAIN_THREAD_GUARD;
	virtual_geometry_enabled = p_enabled;
	RS::get_singleton()->viewport_set_virtual_geometry(viewport, virtual_geometry_enabled, virtual_geometry_error_threshold, virtual_geometry_shadow_error_threshold);
}

bool Viewport::is_virtual_geometry_enabled() const {
	ERR_READ_THREAD_GUARD_V(false);
	return virtual_geometry_enabled;
}

void Viewport::set_virtual_geometry_error_threshold(float p_pixels) {
	ERR_MAIN_THREAD_GUARD;
	virtual_geometry_error_threshold = MAX(p_pixels, 0.0f);
	RS::get_singleton()->viewport_set_virtual_geometry(viewport, virtual_geometry_enabled, virtual_geometry_error_threshold, virtual_geometry_shadow_error_threshold);
}

float Viewport::get_virtual_geometry_error_threshold() const {
	ERR_READ_THREAD_GUARD_V(0);
	return virtual_geometry_error_threshold;
}

void Viewport::set_virtual_geometry_shadow_error_threshold(float p_texels) {
	ERR_MAIN_THREAD_GUARD;
	virtual_geometry_shadow_error_threshold = MAX(p_texels, 0.0f);
	RS::get_singleton()->viewport_set_virtual_geometry(viewport, virtual_geometry_enabled, virtual_geometry_error_threshold, virtual_geometry_shadow_error_threshold);
}

float Viewport::get_virtual_geometry_shadow_error_threshold() const {
	ERR_READ_THREAD_GUARD_V(0);
	return virtual_geometry_shadow_error_threshold;
}

void Viewport::set_mesh_lod_threshold(float p_pixels) {
	ERR_MAIN_THREAD_GUARD;
	mesh_lod_threshold = p_pixels;
	RS::get_singleton()->viewport_set_mesh_lod_threshold(viewport, mesh_lod_threshold);
}

float Viewport::get_mesh_lod_threshold() const {
	ERR_READ_THREAD_GUARD_V(0);
	return mesh_lod_threshold;
}

void Viewport::set_use_occlusion_culling(bool p_use_occlusion_culling) {
	ERR_MAIN_THREAD_GUARD;
	if (use_occlusion_culling == p_use_occlusion_culling) {
		return;
	}

	use_occlusion_culling = p_use_occlusion_culling;
	RS::get_singleton()->viewport_set_use_occlusion_culling(viewport, p_use_occlusion_culling);

	notify_property_list_changed();
}

bool Viewport::is_using_occlusion_culling() const {
	ERR_READ_THREAD_GUARD_V(false);
	return use_occlusion_culling;
}

void Viewport::set_debug_draw(DebugDraw p_debug_draw) {
	ERR_MAIN_THREAD_GUARD;
	debug_draw = p_debug_draw;
	RS::get_singleton()->viewport_set_debug_draw(viewport, RSE::ViewportDebugDraw(p_debug_draw));
}

Viewport::DebugDraw Viewport::get_debug_draw() const {
	ERR_READ_THREAD_GUARD_V(DEBUG_DRAW_DISABLED);
	return debug_draw;
}

int Viewport::get_render_info(RenderInfoType p_type, RenderInfo p_info) {
	ERR_READ_THREAD_GUARD_V(0);
	return RS::get_singleton()->viewport_get_render_info(viewport, RSE::ViewportRenderInfoType(p_type), RSE::ViewportRenderInfo(p_info));
}

void Viewport::set_snap_controls_to_pixels(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	snap_controls_to_pixels = p_enable;
}

bool Viewport::is_snap_controls_to_pixels_enabled() const {
	ERR_READ_THREAD_GUARD_V(false);
	return snap_controls_to_pixels;
}

void Viewport::set_snap_2d_transforms_to_pixel(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	snap_2d_transforms_to_pixel = p_enable;
	RS::get_singleton()->viewport_set_snap_2d_transforms_to_pixel(viewport, snap_2d_transforms_to_pixel);
}

bool Viewport::is_snap_2d_transforms_to_pixel_enabled() const {
	ERR_READ_THREAD_GUARD_V(false);
	return snap_2d_transforms_to_pixel;
}

void Viewport::set_snap_2d_vertices_to_pixel(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	snap_2d_vertices_to_pixel = p_enable;
	RS::get_singleton()->viewport_set_snap_2d_vertices_to_pixel(viewport, snap_2d_vertices_to_pixel);
}

bool Viewport::is_snap_2d_vertices_to_pixel_enabled() const {
	ERR_READ_THREAD_GUARD_V(false);
	return snap_2d_vertices_to_pixel;
}

bool Viewport::gui_is_dragging() const {
	ERR_READ_THREAD_GUARD_V(false);
	return get_section_root_viewport()->gui.global_dragging;
}

bool Viewport::gui_is_drag_successful() const {
	ERR_READ_THREAD_GUARD_V(false);
	return gui.drag_successful;
}

void Viewport::gui_cancel_drag() {
	ERR_MAIN_THREAD_GUARD;
	if (gui_is_dragging()) {
		_perform_drop();
	}
}

void Viewport::set_input_as_handled() {
	ERR_MAIN_THREAD_GUARD;
	if (!handle_input_locally) {
		ERR_FAIL_COND(!is_inside_tree());
		Viewport *vp = this;
		while (true) {
			if (Object::cast_to<Window>(vp)) {
				break;
			}
			if (!vp->get_parent()) {
				break;
			}
			vp = vp->get_parent()->get_viewport();
		}
		if (vp != this) {
			vp->set_input_as_handled();
			return;
		}
	}

	local_input_handled = true;
}

bool Viewport::is_input_handled() const {
	ERR_READ_THREAD_GUARD_V(false);
	if (!handle_input_locally) {
		ERR_FAIL_COND_V(!is_inside_tree(), false);
		const Viewport *vp = this;
		while (true) {
			if (Object::cast_to<Window>(vp)) {
				break;
			}
			if (!vp->get_parent()) {
				break;
			}
			vp = vp->get_parent()->get_viewport();
		}
		if (vp != this) {
			return vp->is_input_handled();
		}
	}
	return local_input_handled;
}

void Viewport::set_handle_input_locally(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	handle_input_locally = p_enable;
}

bool Viewport::is_handling_input_locally() const {
	ERR_READ_THREAD_GUARD_V(false);
	return handle_input_locally;
}

void Viewport::set_propagate_shortcuts_to_parent(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	propagate_shortcuts_to_parent = p_enable;
}

bool Viewport::gui_shortcut_use_focus_owner() const {
	ERR_READ_THREAD_GUARD_V(false);
	return shortcut_use_focus_owner;
}

void Viewport::_refresh_texture_filter_cache() const {
	if (!is_inside_tree()) {
		return;
	}

	switch (default_canvas_item_texture_filter) {
		case DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_NEAREST: {
			default_canvas_item_texture_filter_cache = RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST;
		} break;
		case DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_LINEAR: {
			default_canvas_item_texture_filter_cache = RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR;
		} break;
		case DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS: {
			default_canvas_item_texture_filter_cache = RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS;
		} break;
		case DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS: {
			default_canvas_item_texture_filter_cache = RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS;
		} break;
		case DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_PARENT_NODE: {
			Node *p = get_parent();
			CanvasItem *parent_ci = Object::cast_to<CanvasItem>(p);
			if (parent_ci) {
				default_canvas_item_texture_filter_cache = (RenderingServerEnums::CanvasItemTextureFilter)parent_ci->get_texture_filter_in_tree();
				if (default_canvas_item_texture_filter_cache == RSE::CANVAS_ITEM_TEXTURE_FILTER_DEFAULT) {
					default_canvas_item_texture_filter_cache = RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR;
				}
				break;
			}
			Viewport *parent_vp = Object::cast_to<Viewport>(p);
			if (parent_vp) {
				default_canvas_item_texture_filter_cache = (RenderingServerEnums::CanvasItemTextureFilter)parent_vp->get_texture_filter_in_tree();
				break;
			}
			default_canvas_item_texture_filter_cache = RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR;
		} break;
		default: {
		}
	}
}

void Viewport::_update_texture_filter_changed(bool p_propagate) {
	if (!is_inside_tree()) {
		return;
	}
	_refresh_texture_filter_cache();
	RS::get_singleton()->viewport_set_default_canvas_item_texture_filter(viewport, default_canvas_item_texture_filter_cache);

	if (p_propagate) {
		for (Node *c : iterate_children()) {
			CanvasItem *child_ci = Object::cast_to<CanvasItem>(c);
			if (child_ci) {
				if (child_ci->texture_filter == CanvasItem::TEXTURE_FILTER_PARENT_NODE) {
					child_ci->_update_texture_filter_changed(true);
				}
				continue;
			}
			Viewport *child_vp = Object::cast_to<Viewport>(c);
			if (child_vp && child_vp->default_canvas_item_texture_filter == Viewport::DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_PARENT_NODE) {
				child_vp->_update_texture_filter_changed(true);
			}
		}
	}
}

void Viewport::set_default_canvas_item_texture_filter(DefaultCanvasItemTextureFilter p_filter) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_filter, DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_MAX);

	if (default_canvas_item_texture_filter == p_filter) {
		return;
	}
	default_canvas_item_texture_filter = p_filter;
	_update_texture_filter_changed(true);
}

Viewport::DefaultCanvasItemTextureFilter Viewport::get_default_canvas_item_texture_filter() const {
	ERR_READ_THREAD_GUARD_V(DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_NEAREST);
	return default_canvas_item_texture_filter;
}

RenderingServerEnums::CanvasItemTextureFilter Viewport::get_texture_filter_in_tree() const {
	ERR_READ_THREAD_GUARD_V(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR);
	_refresh_texture_filter_cache();
	return default_canvas_item_texture_filter_cache;
}

void Viewport::_refresh_texture_repeat_cache() const {
	if (!is_inside_tree()) {
		return;
	}

	switch (default_canvas_item_texture_repeat) {
		case DEFAULT_CANVAS_ITEM_TEXTURE_REPEAT_DISABLED: {
			default_canvas_item_texture_repeat_cache = RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED;
		} break;
		case DEFAULT_CANVAS_ITEM_TEXTURE_REPEAT_ENABLED: {
			default_canvas_item_texture_repeat_cache = RSE::CANVAS_ITEM_TEXTURE_REPEAT_ENABLED;
		} break;
		case DEFAULT_CANVAS_ITEM_TEXTURE_REPEAT_MIRROR: {
			default_canvas_item_texture_repeat_cache = RSE::CANVAS_ITEM_TEXTURE_REPEAT_MIRROR;
		} break;
		case DEFAULT_CANVAS_ITEM_TEXTURE_REPEAT_PARENT_NODE: {
			Node *p = get_parent();
			CanvasItem *parent_ci = Object::cast_to<CanvasItem>(p);
			if (parent_ci) {
				default_canvas_item_texture_repeat_cache = (RenderingServerEnums::CanvasItemTextureRepeat)parent_ci->get_texture_repeat_in_tree();
				if (default_canvas_item_texture_repeat_cache == RSE::CANVAS_ITEM_TEXTURE_REPEAT_DEFAULT) {
					default_canvas_item_texture_repeat_cache = RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED;
				}
				break;
			}
			Viewport *parent_vp = Object::cast_to<Viewport>(p);
			if (parent_vp) {
				default_canvas_item_texture_repeat_cache = (RenderingServerEnums::CanvasItemTextureRepeat)parent_vp->get_texture_repeat_in_tree();
				break;
			}
			default_canvas_item_texture_repeat_cache = RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED;
		} break;
		default: {
		}
	}
}

void Viewport::_update_texture_repeat_changed(bool p_propagate) {
	if (!is_inside_tree()) {
		return;
	}
	_refresh_texture_repeat_cache();
	RS::get_singleton()->viewport_set_default_canvas_item_texture_repeat(viewport, default_canvas_item_texture_repeat_cache);

	if (p_propagate) {
		for (Node *c : iterate_children()) {
			CanvasItem *child_ci = Object::cast_to<CanvasItem>(c);
			if (child_ci) {
				if (child_ci->texture_repeat == CanvasItem::TEXTURE_REPEAT_PARENT_NODE) {
					child_ci->_update_texture_repeat_changed(true);
				}
				continue;
			}
			Viewport *child_vp = Object::cast_to<Viewport>(c);
			if (child_vp && child_vp->default_canvas_item_texture_repeat == Viewport::DEFAULT_CANVAS_ITEM_TEXTURE_REPEAT_PARENT_NODE) {
				child_vp->_update_texture_repeat_changed(true);
			}
		}
	}
}

void Viewport::set_default_canvas_item_texture_repeat(DefaultCanvasItemTextureRepeat p_repeat) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_repeat, DEFAULT_CANVAS_ITEM_TEXTURE_REPEAT_MAX);

	if (default_canvas_item_texture_repeat == p_repeat) {
		return;
	}

	default_canvas_item_texture_repeat = p_repeat;
	_update_texture_repeat_changed(true);
}

Viewport::DefaultCanvasItemTextureRepeat Viewport::get_default_canvas_item_texture_repeat() const {
	ERR_READ_THREAD_GUARD_V(DEFAULT_CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	return default_canvas_item_texture_repeat;
}

RenderingServerEnums::CanvasItemTextureRepeat Viewport::get_texture_repeat_in_tree() const {
	ERR_READ_THREAD_GUARD_V(RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	_refresh_texture_repeat_cache();
	return default_canvas_item_texture_repeat_cache;
}

void Viewport::set_vrs_mode(Viewport::VRSMode p_vrs_mode) {
	ERR_MAIN_THREAD_GUARD;
	// Note, set this even if not supported on this hardware, it will only be used if it is but we want to save the value as set by the user.
	vrs_mode = p_vrs_mode;

	switch (p_vrs_mode) {
		case VRS_TEXTURE: {
			RS::get_singleton()->viewport_set_vrs_mode(viewport, RSE::VIEWPORT_VRS_TEXTURE);
		} break;
		case VRS_XR: {
			RS::get_singleton()->viewport_set_vrs_mode(viewport, RSE::VIEWPORT_VRS_XR);
		} break;
		default: {
			RS::get_singleton()->viewport_set_vrs_mode(viewport, RSE::VIEWPORT_VRS_DISABLED);
		} break;
	}

	notify_property_list_changed();
}

Viewport::VRSMode Viewport::get_vrs_mode() const {
	ERR_READ_THREAD_GUARD_V(VRS_DISABLED);
	return vrs_mode;
}

void Viewport::set_vrs_update_mode(VRSUpdateMode p_vrs_update_mode) {
	ERR_MAIN_THREAD_GUARD;

	vrs_update_mode = p_vrs_update_mode;
	switch (p_vrs_update_mode) {
		case VRS_UPDATE_ONCE: {
			RS::get_singleton()->viewport_set_vrs_update_mode(viewport, RSE::VIEWPORT_VRS_UPDATE_ONCE);
		} break;
		case VRS_UPDATE_ALWAYS: {
			RS::get_singleton()->viewport_set_vrs_update_mode(viewport, RSE::VIEWPORT_VRS_UPDATE_ALWAYS);
		} break;
		default: {
			RS::get_singleton()->viewport_set_vrs_update_mode(viewport, RSE::VIEWPORT_VRS_UPDATE_DISABLED);
		} break;
	}
}

Viewport::VRSUpdateMode Viewport::get_vrs_update_mode() const {
	ERR_READ_THREAD_GUARD_V(VRS_UPDATE_DISABLED);
	return vrs_update_mode;
}

void Viewport::set_vrs_texture(Ref<Texture2D> p_texture) {
	ERR_MAIN_THREAD_GUARD;
	vrs_texture = p_texture;

	// TODO need to add something here in case the RID changes
	RID tex = p_texture.is_valid() ? p_texture->get_rid() : RID();
	RS::get_singleton()->viewport_set_vrs_texture(viewport, tex);
}

Ref<Texture2D> Viewport::get_vrs_texture() const {
	ERR_READ_THREAD_GUARD_V(Ref<Texture2D>());
	return vrs_texture;
}

DisplayServerEnums::WindowID Viewport::get_window_id() const {
	ERR_READ_THREAD_GUARD_V(DisplayServerEnums::INVALID_WINDOW_ID);
	return DisplayServerEnums::MAIN_WINDOW_ID;
}

Viewport *Viewport::get_parent_viewport() const {
	ERR_READ_THREAD_GUARD_V(nullptr);
	ERR_FAIL_COND_V(!is_inside_tree(), nullptr);
	if (!get_parent()) {
		return nullptr; //root viewport
	}

	return get_parent()->get_viewport();
}

void Viewport::set_embedding_subwindows(bool p_embed) {
	ERR_THREAD_GUARD;
	if (gui.embed_subwindows_hint == p_embed) {
		return;
	}

	bool allow_change = true;

	if (!is_inside_tree()) {
		// Change can happen since no child window is displayed.
	} else if (gui.embed_subwindows_hint) {
		if (!gui.sub_windows.is_empty()) {
			// Prevent change when this viewport has embedded windows.
			allow_change = false;
		}
	} else {
		Viewport *vp = this;
		while (true) {
			if (!vp->get_parent()) {
				// Root window reached.
				break;
			}
			vp = vp->get_parent()->get_viewport();
			if (vp->is_embedding_subwindows()) {
				for (int i = 0; i < vp->gui.sub_windows.size(); i++) {
					if (is_ancestor_of(vp->gui.sub_windows[i].window)) {
						// Prevent change when this viewport has child windows that are displayed in an ancestor viewport.
						allow_change = false;
						break;
					}
				}
			}
		}

		if (allow_change) {
			Vector<DisplayServerEnums::WindowID> wl = DisplayServer::get_singleton()->get_window_list();
			for (const DisplayServerEnums::WindowID &window_id : wl) {
				const Window *w = Window::get_from_id(window_id);
				if (w && is_ancestor_of(w)) {
					// Prevent change when this viewport has child windows that are displayed as native windows.
					allow_change = false;
					break;
				}
			}
		}
	}

	if (allow_change) {
		gui.embed_subwindows_hint = p_embed;
	} else {
		WARN_PRINT("Can't change \"gui_embed_subwindows\" while a child window is displayed. Consider hiding all child windows before changing this value.");
	}
}

bool Viewport::is_embedding_subwindows() const {
	ERR_READ_THREAD_GUARD_V(false);
	return gui.embed_subwindows_hint;
}

TypedArray<Window> Viewport::get_embedded_subwindows() const {
	TypedArray<Window> windows;
	for (int i = 0; i < gui.sub_windows.size(); i++) {
		windows.append(gui.sub_windows[i].window);
	}

	return windows;
}

void Viewport::set_drag_threshold(int p_threshold) {
	ERR_MAIN_THREAD_GUARD
	gui.drag_threshold = p_threshold;
}

int Viewport::get_drag_threshold() const {
	ERR_READ_THREAD_GUARD_V(10);
	return gui.drag_threshold;
}

void Viewport::subwindow_set_popup_safe_rect(Window *p_window, const Rect2i &p_rect) {
	int index = _sub_window_find(p_window);
	ERR_FAIL_COND(index == -1);

	gui.sub_windows.write[index].parent_safe_rect = p_rect;
}

Rect2i Viewport::subwindow_get_popup_safe_rect(Window *p_window) const {
	int index = _sub_window_find(p_window);
	// FIXME: Re-enable ERR_FAIL_COND after rewriting embedded window popup closing.
	// Currently it is expected, that index == -1 can happen.
	if (index == -1) {
		return Rect2i();
	}
	// ERR_FAIL_COND_V(index == -1, Rect2i());

	return gui.sub_windows[index].parent_safe_rect;
}

void Viewport::set_sdf_oversize(SDFOversize p_sdf_oversize) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_sdf_oversize, SDF_OVERSIZE_MAX);
	sdf_oversize = p_sdf_oversize;
	RS::get_singleton()->viewport_set_sdf_oversize_and_scale(viewport, RSE::ViewportSDFOversize(sdf_oversize), RSE::ViewportSDFScale(sdf_scale));
}

Viewport::SDFOversize Viewport::get_sdf_oversize() const {
	ERR_READ_THREAD_GUARD_V(SDF_OVERSIZE_100_PERCENT);
	return sdf_oversize;
}

void Viewport::set_sdf_scale(SDFScale p_sdf_scale) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_sdf_scale, SDF_SCALE_MAX);
	sdf_scale = p_sdf_scale;
	RS::get_singleton()->viewport_set_sdf_oversize_and_scale(viewport, RSE::ViewportSDFOversize(sdf_oversize), RSE::ViewportSDFScale(sdf_scale));
}

Viewport::SDFScale Viewport::get_sdf_scale() const {
	ERR_READ_THREAD_GUARD_V(SDF_SCALE_100_PERCENT);
	return sdf_scale;
}

Transform2D Viewport::get_screen_transform() const {
	ERR_READ_THREAD_GUARD_V(Transform2D());
	return get_screen_transform_internal();
}

Transform2D Viewport::get_screen_transform_internal(bool p_absolute_position) const {
	ERR_READ_THREAD_GUARD_V(Transform2D());
	return get_final_transform();
}

void Viewport::update_mouse_cursor_state() {
	// Updates need to happen in Window, because SubViewportContainers might be hidden behind other Controls.
	Window *base_window = get_base_window();
	if (base_window) {
		base_window->update_mouse_cursor_state();
	}
}

void Viewport::set_canvas_cull_mask(uint32_t p_canvas_cull_mask) {
	ERR_MAIN_THREAD_GUARD;
	canvas_cull_mask = p_canvas_cull_mask;
	RenderingServer::get_singleton()->viewport_set_canvas_cull_mask(viewport, canvas_cull_mask);
}

uint32_t Viewport::get_canvas_cull_mask() const {
	ERR_READ_THREAD_GUARD_V(0);
	return canvas_cull_mask;
}

void Viewport::set_canvas_cull_mask_bit(uint32_t p_layer, bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_UNSIGNED_INDEX(p_layer, 32);
	if (p_enable) {
		set_canvas_cull_mask(canvas_cull_mask | (1 << p_layer));
	} else {
		set_canvas_cull_mask(canvas_cull_mask & (~(1 << p_layer)));
	}
}

bool Viewport::get_canvas_cull_mask_bit(uint32_t p_layer) const {
	ERR_READ_THREAD_GUARD_V(false);
	ERR_FAIL_UNSIGNED_INDEX_V(p_layer, 32, false);
	return (canvas_cull_mask & (1 << p_layer));
}

#ifdef DEBUG_ENABLED
bool Viewport::is_visible_subviewport() const {
	if (!is_sub_viewport()) {
		return true;
	}
	SubViewportContainer *container = Object::cast_to<SubViewportContainer>(get_parent());
	return container && container->is_visible_in_tree();
}
#endif // DEBUG_ENABLED

void Viewport::_update_audio_listener_2d() {
	if (AudioServer::get_singleton()) {
		AudioServer::get_singleton()->notify_listener_changed();
	}
}

#ifndef _2D_DISABLED
void Viewport::_audio_listener_2d_set(AudioListener2D *p_audio_listener) {
	if (audio_listener_2d == p_audio_listener) {
		return;
	} else if (audio_listener_2d) {
		audio_listener_2d->clear_current();
	}
	audio_listener_2d = p_audio_listener;
}

void Viewport::_audio_listener_2d_remove(AudioListener2D *p_audio_listener) {
	if (audio_listener_2d == p_audio_listener) {
		audio_listener_2d = nullptr;
	}
}

void Viewport::_camera_2d_set(Camera2D *p_camera_2d) {
#if DEBUG_ENABLED
	if (is_camera_2d_override_enabled()) {
		camera_2d_override.set_overridden_camera(p_camera_2d);
		return;
	}
#endif // DEBUG_ENABLED

	camera_2d = p_camera_2d;
}

#ifndef PHYSICS_2D_DISABLED
void Viewport::_cleanup_mouseover_colliders(bool p_clean_all_frames, bool p_paused_only, uint64_t p_frame_reference) {
	List<ObjectID> to_erase;
	List<ObjectID> to_mouse_exit;

	for (const KeyValue<ObjectID, uint64_t> &E : physics_2d_mouseover) {
		if (!p_clean_all_frames && E.value == p_frame_reference) {
			continue;
		}

		Object *o = ObjectDB::get_instance(E.key);
		if (o) {
			CollisionObject2D *co = Object::cast_to<CollisionObject2D>(o);
			if (co && co->is_inside_tree()) {
				if (p_clean_all_frames && p_paused_only && co->can_process()) {
					continue;
				}
				to_mouse_exit.push_back(E.key);
			}
		}
		to_erase.push_back(E.key);
	}

	while (to_erase.size()) {
		physics_2d_mouseover.erase(to_erase.front()->get());
		to_erase.pop_front();
	}

	// Per-shape.
	List<Pair<ObjectID, int>> shapes_to_erase;
	List<Pair<ObjectID, int>> shapes_to_mouse_exit;

	for (KeyValue<Pair<ObjectID, int>, uint64_t> &E : physics_2d_shape_mouseover) {
		if (!p_clean_all_frames && E.value == p_frame_reference) {
			continue;
		}

		Object *o = ObjectDB::get_instance(E.key.first);
		if (o) {
			CollisionObject2D *co = Object::cast_to<CollisionObject2D>(o);
			if (co && co->is_inside_tree()) {
				if (p_clean_all_frames && p_paused_only && co->can_process()) {
					continue;
				}
				shapes_to_mouse_exit.push_back(E.key);
			}
		}
		shapes_to_erase.push_back(E.key);
	}

	while (shapes_to_erase.size()) {
		physics_2d_shape_mouseover.erase(shapes_to_erase.front()->get());
		shapes_to_erase.pop_front();
	}

	while (to_mouse_exit.size()) {
		Object *o = ObjectDB::get_instance(to_mouse_exit.front()->get());
		CollisionObject2D *co = Object::cast_to<CollisionObject2D>(o);
		co->_mouse_exit();
		to_mouse_exit.pop_front();
	}

	while (shapes_to_mouse_exit.size()) {
		Pair<ObjectID, int> e = shapes_to_mouse_exit.front()->get();
		Object *o = ObjectDB::get_instance(e.first);
		CollisionObject2D *co = Object::cast_to<CollisionObject2D>(o);
		co->_mouse_shape_exit(e.second);
		shapes_to_mouse_exit.pop_front();
	}
}
#endif // PHYSICS_2D_DISABLED

AudioListener2D *Viewport::get_audio_listener_2d() const {
	ERR_READ_THREAD_GUARD_V(nullptr);
	return audio_listener_2d;
}

void Viewport::set_as_audio_listener_2d(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	if (p_enable == is_audio_listener_2d_enabled) {
		return;
	}

	is_audio_listener_2d_enabled = p_enable;
	_update_audio_listener_2d();
}

bool Viewport::is_audio_listener_2d() const {
	ERR_READ_THREAD_GUARD_V(false);
	return is_audio_listener_2d_enabled;
}

Camera2D *Viewport::get_camera_2d() const {
	ERR_READ_THREAD_GUARD_V(nullptr);
	return camera_2d;
}

void Viewport::assign_next_enabled_camera_2d(const StringName &p_camera_group) {
	ERR_MAIN_THREAD_GUARD;
	Vector<Node *> camera_list = get_tree()->get_nodes_in_group(p_camera_group);

	Camera2D *new_camera = nullptr;
	for (Node *E : camera_list) {
		Camera2D *cam = Object::cast_to<Camera2D>(E);
		if (!cam) {
			continue; // Non-camera node (e.g. ParallaxBackground).
		}

		if (cam->is_enabled()) {
			new_camera = cam;
			break;
		}
	}

	_camera_2d_set(new_camera);
	if (!camera_2d) {
		set_canvas_transform(Transform2D());
	}
}

#if DEBUG_ENABLED
void Viewport::enable_camera_2d_override(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;

	if (p_enable) {
		camera_2d_override.enable(this, camera_2d);
	} else {
		camera_2d_override.disable(camera_2d);
	}
}

bool Viewport::is_camera_2d_override_enabled() const {
	ERR_READ_THREAD_GUARD_V(false);
	return camera_2d_override.is_enabled();
}

Camera2D *Viewport::get_overridden_camera_2d() const {
	ERR_READ_THREAD_GUARD_V(nullptr);
	ERR_FAIL_COND_V(!camera_2d_override.is_enabled(), nullptr);
	return camera_2d_override.get_overridden_camera();
}

Camera2D *Viewport::get_override_camera_2d() const {
	ERR_READ_THREAD_GUARD_V(nullptr);
	ERR_FAIL_COND_V(!camera_2d_override.is_enabled(), nullptr);
	return camera_2d_override.is_enabled() ? get_camera_2d() : nullptr;
}
#endif // DEBUG_ENABLED
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
AudioListener3D *Viewport::get_audio_listener_3d() const {
	ERR_READ_THREAD_GUARD_V(nullptr);
	return audio_listener_3d;
}

void Viewport::set_as_audio_listener_3d(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	if (p_enable == is_audio_listener_3d_enabled) {
		return;
	}

	is_audio_listener_3d_enabled = p_enable;
	_update_audio_listener_3d();
}

bool Viewport::is_audio_listener_3d() const {
	ERR_READ_THREAD_GUARD_V(false);
	return is_audio_listener_3d_enabled;
}

void Viewport::_update_audio_listener_3d() {
	if (AudioServer::get_singleton()) {
		AudioServer::get_singleton()->notify_listener_changed();
	}
}

void Viewport::_listener_transform_3d_changed_notify() {
}

void Viewport::_audio_listener_3d_set(AudioListener3D *p_listener) {
	if (audio_listener_3d == p_listener) {
		return;
	}

	audio_listener_3d = p_listener;

	_update_audio_listener_3d();
	_listener_transform_3d_changed_notify();
}

bool Viewport::_audio_listener_3d_add(AudioListener3D *p_listener) {
	audio_listener_3d_set.insert(p_listener);
	return audio_listener_3d_set.size() == 1;
}

void Viewport::_audio_listener_3d_remove(AudioListener3D *p_listener) {
	audio_listener_3d_set.erase(p_listener);
	if (audio_listener_3d == p_listener) {
		audio_listener_3d = nullptr;
	}
}

void Viewport::_audio_listener_3d_make_next_current(AudioListener3D *p_exclude) {
	if (audio_listener_3d_set.size() > 0) {
		for (AudioListener3D *E : audio_listener_3d_set) {
			if (p_exclude == E) {
				continue;
			}
			if (!E->is_inside_tree()) {
				continue;
			}
			if (audio_listener_3d != nullptr) {
				return;
			}

			E->make_current();
		}
	} else {
		// Attempt to reset listener to the camera position.
		if (camera_3d != nullptr) {
			_update_audio_listener_3d();
			_camera_3d_transform_changed_notify();
		}
	}
}

#ifndef PHYSICS_3D_DISABLED
void Viewport::_collision_object_3d_input_event(CollisionObject3D *p_object, Camera3D *p_camera, const Ref<InputEvent> &p_input_event, const Vector3 &p_pos, const Vector3 &p_normal, int p_shape) {
	ERR_FAIL_NULL(p_object);
	ERR_FAIL_NULL(p_camera);
	if (!p_object->is_inside_tree() || !p_camera->is_inside_tree()) {
		physics_last_id = ObjectID();
		return;
	}

	Transform3D object_transform = p_object->get_global_transform();
	Transform3D camera_transform = p_camera->get_global_transform();
	ObjectID id = p_object->get_instance_id();

	// Avoid sending the fake event unnecessarily if nothing really changed in the context.
	if (object_transform == physics_last_object_transform && camera_transform == physics_last_camera_transform && physics_last_id == id) {
		Ref<InputEventMouseMotion> mm = p_input_event;
		if (mm.is_valid() && mm->get_device() == InputEvent::DEVICE_ID_INTERNAL) {
			return; // Discarded.
		}
	}
	p_object->_input_event_call(camera_3d, p_input_event, p_pos, p_normal, p_shape);
	physics_last_object_transform = object_transform;
	physics_last_camera_transform = camera_transform;
	physics_last_id = id;
}
#endif // PHYSICS_3D_DISABLED

Camera3D *Viewport::get_camera_3d() const {
	ERR_READ_THREAD_GUARD_V(nullptr);
	return camera_3d;
}

void Viewport::_camera_3d_transform_changed_notify() {
}

void Viewport::_camera_3d_set(Camera3D *p_camera) {
	if (camera_3d == p_camera) {
		return;
	}

#if DEBUG_ENABLED
	if (is_camera_3d_override_enabled()) {
		camera_3d_override.set_overridden_camera(p_camera);
		return;
	}
#endif // DEBUG_ENABLED

	if (camera_3d) {
		camera_3d->notification(Camera3D::NOTIFICATION_LOST_CURRENT);
	}

	camera_3d = p_camera;

	if (camera_3d) {
		RenderingServer::get_singleton()->viewport_attach_camera(viewport, camera_3d->get_camera());
	} else {
		RenderingServer::get_singleton()->viewport_attach_camera(viewport, RID());
	}

	if (camera_3d) {
		camera_3d->notification(Camera3D::NOTIFICATION_BECAME_CURRENT);
	}

	_update_audio_listener_3d();
	_camera_3d_transform_changed_notify();
}

bool Viewport::_camera_3d_add(Camera3D *p_camera) {
	camera_3d_set.insert(p_camera);
	return camera_3d_set.size() == 1;
}

void Viewport::_camera_3d_remove(Camera3D *p_camera) {
	camera_3d_set.erase(p_camera);
	if (camera_3d == p_camera) {
		_camera_3d_set(nullptr);
	}
}

void Viewport::_camera_3d_make_next_current(Camera3D *p_exclude) {
	for (Camera3D *E : camera_3d_set) {
		if (p_exclude == E) {
			continue;
		}
		if (!E->is_inside_tree()) {
			continue;
		}
		if (camera_3d != nullptr) {
			return;
		}

		E->make_current();
	}
}

#if DEBUG_ENABLED
void Viewport::enable_camera_3d_override(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;

	if (p_enable) {
		camera_3d_override.enable(this, camera_3d);
	} else {
		camera_3d_override.disable(camera_3d);
	}
}

bool Viewport::is_camera_3d_override_enabled() const {
	ERR_READ_THREAD_GUARD_V(false);
	return camera_3d_override.is_enabled();
}

Camera3D *Viewport::get_overridden_camera_3d() const {
	ERR_READ_THREAD_GUARD_V(nullptr);
	ERR_FAIL_COND_V(!camera_3d_override.is_enabled(), nullptr);
	return camera_3d_override.get_overridden_camera();
}

Camera3D *Viewport::get_override_camera_3d() const {
	ERR_READ_THREAD_GUARD_V(nullptr);
	ERR_FAIL_COND_V(!camera_3d_override.is_enabled(), nullptr);
	return get_camera_3d();
}
#endif //DEBUG_ENABLED

void Viewport::set_disable_3d(bool p_disable) {
	ERR_MAIN_THREAD_GUARD;
	disable_3d = p_disable;
	RenderingServer::get_singleton()->viewport_set_disable_3d(viewport, disable_3d);
}

bool Viewport::is_3d_disabled() const {
	ERR_READ_THREAD_GUARD_V(false);
	return disable_3d;
}

Ref<World3D> Viewport::get_world_3d() const {
	ERR_READ_THREAD_GUARD_V(Ref<World3D>());
	return world_3d;
}

Ref<World3D> Viewport::find_world_3d() const {
	ERR_READ_THREAD_GUARD_V(Ref<World3D>());
	if (own_world_3d.is_valid()) {
		return own_world_3d;
	} else if (world_3d.is_valid()) {
		return world_3d;
	} else if (parent) {
		return parent->find_world_3d();
	} else {
		return Ref<World3D>();
	}
}

void Viewport::set_world_3d(const Ref<World3D> &p_world_3d) {
	ERR_MAIN_THREAD_GUARD;
	if (world_3d == p_world_3d) {
		return;
	}

	if (is_inside_tree()) {
		_propagate_exit_world_3d(this);
	}

	if (own_world_3d.is_valid() && world_3d.is_valid()) {
		world_3d->disconnect_changed(callable_mp(this, &Viewport::_own_world_3d_changed));
	}

	world_3d = p_world_3d;

	if (own_world_3d.is_valid()) {
		if (world_3d.is_valid()) {
			own_world_3d = world_3d->duplicate();
			world_3d->connect_changed(callable_mp(this, &Viewport::_own_world_3d_changed));
		} else {
			own_world_3d.instantiate();
		}
	}

	if (is_inside_tree()) {
		_propagate_enter_world_3d(this);
	}

	if (is_inside_tree()) {
		const Ref<World3D> found_world_3d = find_world_3d();
		if (found_world_3d.is_valid()) {
			RenderingServer::get_singleton()->viewport_set_scenario(viewport, found_world_3d->get_scenario());
		} else {
			RenderingServer::get_singleton()->viewport_set_scenario(viewport, RID());
		}
	}

	_update_audio_listener_3d();
}

void Viewport::_own_world_3d_changed() {
	ERR_FAIL_COND(world_3d.is_null());
	ERR_FAIL_COND(own_world_3d.is_null());

	if (is_inside_tree()) {
		_propagate_exit_world_3d(this);
	}

	own_world_3d = world_3d->duplicate();

	if (is_inside_tree()) {
		_propagate_enter_world_3d(this);
	}

	if (is_inside_tree()) {
		const Ref<World3D> found_world_3d = find_world_3d();
		if (found_world_3d.is_valid()) {
			RenderingServer::get_singleton()->viewport_set_scenario(viewport, found_world_3d->get_scenario());
		} else {
			RenderingServer::get_singleton()->viewport_set_scenario(viewport, RID());
		}
	}

	_update_audio_listener_3d();
}

void Viewport::set_use_own_world_3d(bool p_use_own_world_3d) {
	ERR_MAIN_THREAD_GUARD;
	if (p_use_own_world_3d == own_world_3d.is_valid()) {
		return;
	}

	if (is_inside_tree()) {
		_propagate_exit_world_3d(this);
	}

	if (p_use_own_world_3d) {
		if (world_3d.is_valid()) {
			own_world_3d = world_3d->duplicate();
			world_3d->connect_changed(callable_mp(this, &Viewport::_own_world_3d_changed));
		} else {
			own_world_3d.instantiate();
		}
	} else {
		own_world_3d = Ref<World3D>();
		if (world_3d.is_valid()) {
			world_3d->disconnect_changed(callable_mp(this, &Viewport::_own_world_3d_changed));
		}
	}

	if (is_inside_tree()) {
		_propagate_enter_world_3d(this);
	}

	if (is_inside_tree()) {
		const Ref<World3D> found_world_3d = find_world_3d();
		if (found_world_3d.is_valid()) {
			RenderingServer::get_singleton()->viewport_set_scenario(viewport, found_world_3d->get_scenario());
		} else {
			RenderingServer::get_singleton()->viewport_set_scenario(viewport, RID());
		}
	}

	_update_audio_listener_3d();
}

bool Viewport::is_using_own_world_3d() const {
	ERR_READ_THREAD_GUARD_V(false);
	return own_world_3d.is_valid();
}

void Viewport::_propagate_enter_world_3d(Node *p_node) {
	if (p_node != this) {
		if (!p_node->is_inside_tree()) { //may not have entered scene yet
			return;
		}

		if (Object::cast_to<Node3D>(p_node) || Object::cast_to<WorldEnvironment>(p_node)) {
			p_node->notification(Node3D::NOTIFICATION_ENTER_WORLD);
		} else {
			Viewport *v = Object::cast_to<Viewport>(p_node);
			if (v) {
				if (v->world_3d.is_valid() || v->own_world_3d.is_valid()) {
					return;
				}
			}
		}
	}

	for (int i = 0; i < p_node->get_child_count(); i++) {
		_propagate_enter_world_3d(p_node->get_child(i));
	}
}

void Viewport::_propagate_exit_world_3d(Node *p_node) {
	if (p_node != this) {
		if (!p_node->is_inside_tree()) { //may have exited scene already
			return;
		}

		if (Object::cast_to<Node3D>(p_node) || Object::cast_to<WorldEnvironment>(p_node)) {
			p_node->notification(Node3D::NOTIFICATION_EXIT_WORLD);
		} else {
			Viewport *v = Object::cast_to<Viewport>(p_node);
			if (v) {
				if (v->world_3d.is_valid() || v->own_world_3d.is_valid()) {
					return;
				}
			}
		}
	}

	for (int i = 0; i < p_node->get_child_count(); i++) {
		_propagate_exit_world_3d(p_node->get_child(i));
	}
}

#ifndef XR_DISABLED
void Viewport::set_use_xr(bool p_use_xr) {
	ERR_MAIN_THREAD_GUARD;

	if (use_xr != p_use_xr) {
		use_xr = p_use_xr;
		RS::get_singleton()->viewport_set_use_xr(viewport, use_xr);

#ifndef XR_DISABLED
		if (use_xr) {
			// Note: use_xr is ONLY used for the primary XR viewport.
			// Any additional (sub)viewports for composition layers and
			// other purposes should not have use_xr set.
			_check_xr_size();

			// Enable internal process as we need to check for recommended size changes each frame
			// (though size changes should only happen sporadically).
			_update_internal_process();
		} else
#endif // XR_DISABLED
		{
			// No longer check for recommended size changes in internal process (dynamic 3D scaling may still poll).
			_update_internal_process();

			// Reset render target override textures.
			RID rt = RS::get_singleton()->viewport_get_render_target(viewport);
			RSG::texture_storage->render_target_set_override(rt, RID(), RID(), RID(), RID());
		}

		notify_property_list_changed();
	}
}

bool Viewport::is_using_xr() const {
	ERR_READ_THREAD_GUARD_V(false);
	return use_xr;
}
#endif // XR_DISABLED

void Viewport::set_scaling_3d_mode(Scaling3DMode p_scaling_3d_mode) {
	ERR_MAIN_THREAD_GUARD;
	if (scaling_3d_mode == p_scaling_3d_mode) {
		return;
	}

	scaling_3d_mode = p_scaling_3d_mode;
	RS::get_singleton()->viewport_set_scaling_3d_mode(viewport, (RSE::ViewportScaling3DMode)(int)p_scaling_3d_mode);
}

Viewport::Scaling3DMode Viewport::get_scaling_3d_mode() const {
	ERR_READ_THREAD_GUARD_V(SCALING_3D_MODE_BILINEAR);
	return scaling_3d_mode;
}

void Viewport::set_scaling_3d_history_scale(float p_history_scale) {
	ERR_MAIN_THREAD_GUARD;
	const float history_scale = CLAMP(p_history_scale, 1.0f, 2.0f);
	if (scaling_3d_history_scale == history_scale) {
		return;
	}
	scaling_3d_history_scale = history_scale;
	RS::get_singleton()->viewport_set_scaling_3d_history_scale(viewport, history_scale);
}

float Viewport::get_scaling_3d_history_scale() const {
	ERR_READ_THREAD_GUARD_V(0);
	return scaling_3d_history_scale;
}

void Viewport::set_scaling_3d_scale(float p_scaling_3d_scale) {
	ERR_MAIN_THREAD_GUARD;
	// Clamp to reasonable values that are actually useful.
	// Values above 2.0 don't serve a practical purpose since the viewport
	// isn't displayed with mipmaps.
	scaling_3d_scale = CLAMP(p_scaling_3d_scale, 0.1, 2.0);

	RS::get_singleton()->viewport_set_scaling_3d_scale(viewport, scaling_3d_scale);
}

float Viewport::get_scaling_3d_scale() const {
	ERR_READ_THREAD_GUARD_V(0);
	return scaling_3d_scale;
}

void Viewport::_update_internal_process() {
	bool needed = scaling_3d_dynamic; // Polls the controller's scale and state (signal, remember).
#ifndef XR_DISABLED
	needed = needed || use_xr; // Recommended size changes.
#endif // XR_DISABLED
	set_process_internal(needed);
}

void Viewport::set_scaling_3d_dynamic(bool p_enabled) {
	ERR_MAIN_THREAD_GUARD;
	if (scaling_3d_dynamic == p_enabled) {
		return;
	}
	scaling_3d_dynamic = p_enabled;
	RS::get_singleton()->viewport_set_scaling_3d_dynamic(viewport, p_enabled);
	scaling_3d_dynamic_last_scale = scaling_3d_scale;
	scaling_3d_dynamic_last_state = p_enabled ? SCALING_3D_DYNAMIC_STATE_STARTING : SCALING_3D_DYNAMIC_STATE_OFF;
	if (p_enabled) {
		if (scaling_3d_dynamic_remember && is_inside_tree()) {
			_scaling_3d_dynamic_load_remembered();
		}
	} else {
		// A remembered scale was given to the server as the starting scale: give it back the user's.
		RS::get_singleton()->viewport_set_scaling_3d_scale(viewport, scaling_3d_scale);
	}
	_update_internal_process();
}

bool Viewport::is_scaling_3d_dynamic() const {
	ERR_READ_THREAD_GUARD_V(false);
	return scaling_3d_dynamic;
}

void Viewport::set_scaling_3d_dynamic_target_fps(float p_fps) {
	ERR_MAIN_THREAD_GUARD;
	scaling_3d_dynamic_target_fps = MAX(p_fps, 1.0f);
	RS::get_singleton()->viewport_set_scaling_3d_dynamic_target_fps(viewport, scaling_3d_dynamic_target_fps);
}

float Viewport::get_scaling_3d_dynamic_target_fps() const {
	ERR_READ_THREAD_GUARD_V(60.0);
	return scaling_3d_dynamic_target_fps;
}

void Viewport::set_scaling_3d_dynamic_min_scale(float p_scale) {
	ERR_MAIN_THREAD_GUARD;
	scaling_3d_dynamic_min_scale = CLAMP(p_scale, 0.1f, 2.0f);
	RS::get_singleton()->viewport_set_scaling_3d_dynamic_min_scale(viewport, scaling_3d_dynamic_min_scale);
}

float Viewport::get_scaling_3d_dynamic_min_scale() const {
	ERR_READ_THREAD_GUARD_V(0.5);
	return scaling_3d_dynamic_min_scale;
}

void Viewport::set_scaling_3d_dynamic_max_scale(float p_scale) {
	ERR_MAIN_THREAD_GUARD;
	scaling_3d_dynamic_max_scale = CLAMP(p_scale, 0.1f, 2.0f);
	RS::get_singleton()->viewport_set_scaling_3d_dynamic_max_scale(viewport, scaling_3d_dynamic_max_scale);
}

float Viewport::get_scaling_3d_dynamic_max_scale() const {
	ERR_READ_THREAD_GUARD_V(1.0);
	return scaling_3d_dynamic_max_scale;
}

void Viewport::set_scaling_3d_dynamic_step(float p_step) {
	ERR_MAIN_THREAD_GUARD;
	scaling_3d_dynamic_step = CLAMP(p_step, 0.01f, 0.25f);
	RS::get_singleton()->viewport_set_scaling_3d_dynamic_step(viewport, scaling_3d_dynamic_step);
}

float Viewport::get_scaling_3d_dynamic_step() const {
	ERR_READ_THREAD_GUARD_V(0.05);
	return scaling_3d_dynamic_step;
}

void Viewport::set_scaling_3d_dynamic_remember(bool p_enabled) {
	ERR_MAIN_THREAD_GUARD;
	if (scaling_3d_dynamic_remember == p_enabled) {
		return;
	}
	scaling_3d_dynamic_remember = p_enabled;
	if (p_enabled && scaling_3d_dynamic && is_inside_tree()) {
		_scaling_3d_dynamic_load_remembered();
	}
}

bool Viewport::is_scaling_3d_dynamic_remember() const {
	ERR_READ_THREAD_GUARD_V(false);
	return scaling_3d_dynamic_remember;
}

float Viewport::get_scaling_3d_effective_scale() const {
	ERR_READ_THREAD_GUARD_V(1.0);
	return RS::get_singleton()->viewport_get_scaling_3d_effective_scale(viewport);
}

Viewport::Scaling3DDynamicState Viewport::get_scaling_3d_dynamic_state() const {
	ERR_READ_THREAD_GUARD_V(SCALING_3D_DYNAMIC_STATE_OFF);
	return Scaling3DDynamicState(RS::get_singleton()->viewport_get_scaling_3d_dynamic_state(viewport));
}

Viewport::Scaling3DDynamicSource Viewport::get_scaling_3d_dynamic_source() const {
	ERR_READ_THREAD_GUARD_V(SCALING_3D_DYNAMIC_SOURCE_NONE);
	return Scaling3DDynamicSource(RS::get_singleton()->viewport_get_scaling_3d_dynamic_source(viewport));
}

void Viewport::_scaling_3d_dynamic_poll() {
	if (scaling_3d_dynamic_remember) {
		_scaling_3d_dynamic_check_window_mode();
	}
	const float scale = RS::get_singleton()->viewport_get_scaling_3d_effective_scale(viewport);
	const Scaling3DDynamicState state = Scaling3DDynamicState(RS::get_singleton()->viewport_get_scaling_3d_dynamic_state(viewport));
	if (scale != scaling_3d_dynamic_last_scale) {
		scaling_3d_dynamic_last_scale = scale;
		emit_signal(SNAME("scaling_3d_effective_scale_changed"), scale);
	}
	if (state != scaling_3d_dynamic_last_state) {
		scaling_3d_dynamic_last_state = state;
		// A settled scale is what the next start should begin from.
		if (state == SCALING_3D_DYNAMIC_STATE_STABLE && scaling_3d_dynamic_remember) {
			_scaling_3d_dynamic_save_remembered();
		}
	}
}

// Remembered scales live in user://, which is already per machine (per browser profile on the web), in one section
// per GPU and renderer, keyed by the viewport's path and the window mode (user answer on task 75: windowed and
// fullscreen are different pixel counts and often different refresh rates, so a scale settled in one says little about
// the other). A key without the mode is what task 75 wrote: read once as a fallback, then rewritten with the mode.
static const char *SCALING_3D_DYNAMIC_REMEMBER_FILE = "user://scaling_3d_dynamic.cfg";

String Viewport::_scaling_3d_dynamic_remember_section() const {
	return RS::get_singleton()->get_current_rendering_method() + " " + RS::get_singleton()->get_video_adapter_name();
}

Window *Viewport::_scaling_3d_dynamic_display_window() {
	if (!is_inside_tree()) {
		return nullptr;
	}
	// The window on the display: a SubViewport's, or an embedded window's host.
	Window *w = get_base_window();
	while (w && w->is_embedded()) {
		Viewport *host = w->get_parent_viewport();
		w = host ? host->get_base_window() : nullptr;
	}
	return w;
}

String Viewport::_scaling_3d_dynamic_window_mode() {
	const Window *w = _scaling_3d_dynamic_display_window();
	switch (w ? w->get_mode() : Window::MODE_WINDOWED) {
		case Window::MODE_FULLSCREEN:
			return "fullscreen";
		case Window::MODE_EXCLUSIVE_FULLSCREEN:
			return "exclusive_fullscreen";
		default:
			return "windowed"; // Maximized and minimized are windowed too.
	}
}

void Viewport::_scaling_3d_dynamic_check_window_mode() {
	// The mode is asked of the display server, which can mean a round trip to the window system: only when the
	// window's size changed (a mode change always resizes it), and every 30 polls in case the size lands first.
	const Window *w = _scaling_3d_dynamic_display_window();
	const Size2i window_size = w ? w->get_size() : Size2i();
	if (window_size == scaling_3d_dynamic_window_size && ++scaling_3d_dynamic_mode_polls < 30) {
		return;
	}
	scaling_3d_dynamic_window_size = window_size;
	scaling_3d_dynamic_mode_polls = 0;
	if (scaling_3d_dynamic_remember_mode.is_empty() || _scaling_3d_dynamic_window_mode() == scaling_3d_dynamic_remember_mode) {
		return;
	}
	// A new mode: start from what was settled in it before, if anything; the next stable scale is saved for it.
	scaling_3d_dynamic_saved_scale = -1.0;
	_scaling_3d_dynamic_load_remembered();
}

void Viewport::_scaling_3d_dynamic_load_remembered() {
	if (Engine::get_singleton()->is_editor_hint() || !is_inside_tree()) {
		return;
	}
	const String mode = _scaling_3d_dynamic_window_mode();
	scaling_3d_dynamic_remember_mode = mode;
	Ref<ConfigFile> config;
	config.instantiate();
	if (config->load(SCALING_3D_DYNAMIC_REMEMBER_FILE) != OK) {
		return;
	}
	const String section = _scaling_3d_dynamic_remember_section();
	const String path = String(get_path());
	const String key = path + "@" + mode;
	float saved = -1.0;
	if (config->has_section_key(section, key)) {
		saved = CLAMP(float(config->get_value(section, key)), 0.1f, 2.0f);
	} else if (config->has_section_key(section, path)) {
		// Saved before the mode was part of the key: it becomes this mode's, and the old key goes.
		saved = CLAMP(float(config->get_value(section, path)), 0.1f, 2.0f);
		config->erase_section_key(section, path);
		config->set_value(section, key, saved);
		if (config->save(SCALING_3D_DYNAMIC_REMEMBER_FILE) == OK) {
			print_verbose(vformat("Dynamic 3D resolution: moved the remembered scale %.2f of %s to %s.", saved, path, mode));
		}
	}
	if (saved < 0.0f) {
		return;
	}
	scaling_3d_dynamic_saved_scale = saved;
	scaling_3d_dynamic_last_scale = saved;
	print_verbose(vformat("Dynamic 3D resolution: %s starts from its remembered scale %.2f (%s).", path, saved, mode));
	// The server's starting scale; the scaling_3d_scale property keeps the user's value.
	RS::get_singleton()->viewport_set_scaling_3d_scale(viewport, saved);
}

void Viewport::_scaling_3d_dynamic_save_remembered() {
	if (Engine::get_singleton()->is_editor_hint() || !is_inside_tree()) {
		return;
	}
	const String mode = _scaling_3d_dynamic_window_mode();
	if (mode != scaling_3d_dynamic_remember_mode) {
		scaling_3d_dynamic_remember_mode = mode;
		scaling_3d_dynamic_saved_scale = -1.0;
	}
	const float scale = scaling_3d_dynamic_last_scale;
	if (scaling_3d_dynamic_saved_scale >= 0.0f && Math::abs(scale - scaling_3d_dynamic_saved_scale) < 0.001f) {
		return;
	}
	Ref<ConfigFile> config;
	config.instantiate();
	config->load(SCALING_3D_DYNAMIC_REMEMBER_FILE); // A missing file is fine: it is created.
	const String section = _scaling_3d_dynamic_remember_section();
	const String path = String(get_path());
	config->set_value(section, path + "@" + mode, scale);
	if (config->has_section_key(section, path)) {
		config->erase_section_key(section, path); // A pre-mode key would otherwise seed the other modes.
	}
	if (config->save(SCALING_3D_DYNAMIC_REMEMBER_FILE) == OK) {
		scaling_3d_dynamic_saved_scale = scale;
		print_verbose(vformat("Dynamic 3D resolution: remembered scale %.2f for %s (%s).", scale, path, mode));
	}
}

void Viewport::set_fsr_sharpness(float p_fsr_sharpness) {
	ERR_MAIN_THREAD_GUARD;
	if (fsr_sharpness == p_fsr_sharpness) {
		return;
	}

	if (p_fsr_sharpness < 0.0f) {
		p_fsr_sharpness = 0.0f;
	}

	fsr_sharpness = p_fsr_sharpness;
	RS::get_singleton()->viewport_set_fsr_sharpness(viewport, p_fsr_sharpness);
}

float Viewport::get_fsr_sharpness() const {
	ERR_READ_THREAD_GUARD_V(0);
	return fsr_sharpness;
}

void Viewport::set_dlss_quality(DLSSQuality p_quality) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_quality, DLSS_QUALITY_MAX);
	if (dlss_quality == p_quality) {
		return;
	}

	dlss_quality = p_quality;
	RS::get_singleton()->viewport_set_dlss_quality(viewport, (RSE::ViewportDLSSQuality)(int)p_quality);
}

void Viewport::set_dlss_ray_reconstruction(bool p_enabled) {
	ERR_MAIN_THREAD_GUARD;
	if (dlss_ray_reconstruction == p_enabled) {
		return;
	}

	dlss_ray_reconstruction = p_enabled;
	RS::get_singleton()->viewport_set_dlss_ray_reconstruction(viewport, p_enabled);
}

bool Viewport::is_dlss_ray_reconstruction_enabled() const {
	ERR_READ_THREAD_GUARD_V(false);
	return dlss_ray_reconstruction;
}

void Viewport::set_fsr3_quality(FSR3Quality p_quality) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_quality, FSR3_QUALITY_MAX);
	if (fsr3_quality == p_quality) {
		return;
	}

	fsr3_quality = p_quality;
	RS::get_singleton()->viewport_set_fsr3_quality(viewport, (RSE::ViewportFSR3Quality)(int)p_quality);
}

Viewport::FSR3Quality Viewport::get_fsr3_quality() const {
	ERR_READ_THREAD_GUARD_V(FSR3_QUALITY_QUALITY);
	return fsr3_quality;
}

Viewport::DLSSQuality Viewport::get_dlss_quality() const {
	ERR_READ_THREAD_GUARD_V(DLSS_QUALITY_QUALITY);
	return dlss_quality;
}

void Viewport::set_dlss_frame_generation(DLSSFrameGeneration p_mode) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_mode, DLSS_FRAME_GENERATION_MAX);
	if (dlss_frame_generation == p_mode) {
		return;
	}

	dlss_frame_generation = p_mode;
	RS::get_singleton()->viewport_set_dlss_frame_generation(viewport, (RSE::ViewportDLSSFrameGeneration)(int)p_mode);
}

Viewport::DLSSFrameGeneration Viewport::get_dlss_frame_generation() const {
	ERR_READ_THREAD_GUARD_V(DLSS_FRAME_GENERATION_DISABLED);
	return dlss_frame_generation;
}

void Viewport::set_fsr3_frame_generation(FSR3FrameGeneration p_mode) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX(p_mode, FSR3_FRAME_GENERATION_MAX);
	if (fsr3_frame_generation == p_mode) {
		return;
	}
	fsr3_frame_generation = p_mode;
	RS::get_singleton()->viewport_set_fsr3_frame_generation(viewport, (RSE::ViewportFSR3FrameGeneration)(int)p_mode);
}

Viewport::FSR3FrameGeneration Viewport::get_fsr3_frame_generation() const {
	ERR_READ_THREAD_GUARD_V(FSR3_FRAME_GENERATION_DISABLED);
	return fsr3_frame_generation;
}

void Viewport::reset_temporal_history() {
	ERR_MAIN_THREAD_GUARD;
	RS::get_singleton()->viewport_reset_temporal_history(viewport);
}

void Viewport::set_texture_mipmap_bias(float p_texture_mipmap_bias) {
	ERR_MAIN_THREAD_GUARD;
	if (texture_mipmap_bias == p_texture_mipmap_bias) {
		return;
	}

	texture_mipmap_bias = p_texture_mipmap_bias;
	RS::get_singleton()->viewport_set_texture_mipmap_bias(viewport, p_texture_mipmap_bias);
}

float Viewport::get_texture_mipmap_bias() const {
	ERR_READ_THREAD_GUARD_V(0);
	return texture_mipmap_bias;
}

void Viewport::set_anisotropic_filtering_level(AnisotropicFiltering p_anisotropic_filtering_level) {
	ERR_MAIN_THREAD_GUARD;
	if (anisotropic_filtering_level == p_anisotropic_filtering_level) {
		return;
	}

	anisotropic_filtering_level = p_anisotropic_filtering_level;
	RS::get_singleton()->viewport_set_anisotropic_filtering_level(viewport, (RSE::ViewportAnisotropicFiltering)(int)p_anisotropic_filtering_level);
}

Viewport::AnisotropicFiltering Viewport::get_anisotropic_filtering_level() const {
	ERR_READ_THREAD_GUARD_V(ANISOTROPY_DISABLED);
	return anisotropic_filtering_level;
}

#endif // _3D_DISABLED

void Viewport::_propagate_world_2d_changed(Node *p_node) {
	if (p_node != this) {
		if (Object::cast_to<CanvasItem>(p_node)) {
			p_node->notification(CanvasItem::NOTIFICATION_WORLD_2D_CHANGED);
		} else {
			Viewport *v = Object::cast_to<Viewport>(p_node);
			if (v) {
				if (v->world_2d.is_valid()) {
					return;
				}
			}
		}
	}

	for (int i = 0; i < p_node->get_child_count(); ++i) {
		_propagate_world_2d_changed(p_node->get_child(i));
	}
}

void Viewport::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_world_2d", "world_2d"), &Viewport::set_world_2d);
	ClassDB::bind_method(D_METHOD("get_world_2d"), &Viewport::get_world_2d);
	ClassDB::bind_method(D_METHOD("find_world_2d"), &Viewport::find_world_2d);

	ClassDB::bind_method(D_METHOD("set_canvas_transform", "xform"), &Viewport::set_canvas_transform);
	ClassDB::bind_method(D_METHOD("get_canvas_transform"), &Viewport::get_canvas_transform);

	ClassDB::bind_method(D_METHOD("set_global_canvas_transform", "xform"), &Viewport::set_global_canvas_transform);
	ClassDB::bind_method(D_METHOD("get_global_canvas_transform"), &Viewport::get_global_canvas_transform);
	ClassDB::bind_method(D_METHOD("get_stretch_transform"), &Viewport::get_stretch_transform);
	ClassDB::bind_method(D_METHOD("get_final_transform"), &Viewport::get_final_transform);
	ClassDB::bind_method(D_METHOD("get_screen_transform"), &Viewport::get_screen_transform);

	ClassDB::bind_method(D_METHOD("get_visible_rect"), &Viewport::get_visible_rect);
	ClassDB::bind_method(D_METHOD("set_transparent_background", "enable"), &Viewport::set_transparent_background);
	ClassDB::bind_method(D_METHOD("has_transparent_background"), &Viewport::has_transparent_background);
	ClassDB::bind_method(D_METHOD("set_use_hdr_2d", "enable"), &Viewport::set_use_hdr_2d);
	ClassDB::bind_method(D_METHOD("is_using_hdr_2d"), &Viewport::is_using_hdr_2d);

	ClassDB::bind_method(D_METHOD("set_msaa_2d", "msaa"), &Viewport::set_msaa_2d);
	ClassDB::bind_method(D_METHOD("get_msaa_2d"), &Viewport::get_msaa_2d);

	ClassDB::bind_method(D_METHOD("set_msaa_3d", "msaa"), &Viewport::set_msaa_3d);
	ClassDB::bind_method(D_METHOD("get_msaa_3d"), &Viewport::get_msaa_3d);

	ClassDB::bind_method(D_METHOD("set_screen_space_aa", "screen_space_aa"), &Viewport::set_screen_space_aa);
	ClassDB::bind_method(D_METHOD("get_screen_space_aa"), &Viewport::get_screen_space_aa);

	ClassDB::bind_method(D_METHOD("set_raytracing_quality", "feature", "quality"), &Viewport::set_raytracing_quality);
	ClassDB::bind_method(D_METHOD("get_raytracing_quality", "feature"), &Viewport::get_raytracing_quality);
	ClassDB::bind_method(D_METHOD("is_raytracing_supported"), &Viewport::is_raytracing_supported);
	ClassDB::bind_method(D_METHOD("set_shadow_clipmap_quality", "quality"), &Viewport::set_shadow_clipmap_quality);
	ClassDB::bind_method(D_METHOD("get_shadow_clipmap_quality"), &Viewport::get_shadow_clipmap_quality);
	ClassDB::bind_method(D_METHOD("is_shadow_clipmap_supported"), &Viewport::is_shadow_clipmap_supported);
	ClassDB::bind_method(D_METHOD("set_use_taa", "enable"), &Viewport::set_use_taa);
	ClassDB::bind_method(D_METHOD("is_using_taa"), &Viewport::is_using_taa);

	ClassDB::bind_method(D_METHOD("set_use_debanding", "enable"), &Viewport::set_use_debanding);
	ClassDB::bind_method(D_METHOD("is_using_debanding"), &Viewport::is_using_debanding);

	ClassDB::bind_method(D_METHOD("set_use_occlusion_culling", "enable"), &Viewport::set_use_occlusion_culling);
	ClassDB::bind_method(D_METHOD("is_using_occlusion_culling"), &Viewport::is_using_occlusion_culling);

	ClassDB::bind_method(D_METHOD("set_debug_draw", "debug_draw"), &Viewport::set_debug_draw);
	ClassDB::bind_method(D_METHOD("get_debug_draw"), &Viewport::get_debug_draw);

	ClassDB::bind_method(D_METHOD("set_use_oversampling", "enable"), &Viewport::set_use_oversampling);
	ClassDB::bind_method(D_METHOD("is_using_oversampling"), &Viewport::is_using_oversampling);

	ClassDB::bind_method(D_METHOD("set_oversampling_override", "oversampling"), &Viewport::set_oversampling_override);
	ClassDB::bind_method(D_METHOD("get_oversampling_override"), &Viewport::get_oversampling_override);

	ClassDB::bind_method(D_METHOD("get_oversampling"), &Viewport::get_oversampling);

	ClassDB::bind_method(D_METHOD("get_render_info", "type", "info"), &Viewport::get_render_info);

	ClassDB::bind_method(D_METHOD("get_texture"), &Viewport::get_texture);

#if !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)
	ClassDB::bind_method(D_METHOD("set_physics_object_picking", "enable"), &Viewport::set_physics_object_picking);
	ClassDB::bind_method(D_METHOD("get_physics_object_picking"), &Viewport::get_physics_object_picking);
	ClassDB::bind_method(D_METHOD("set_physics_object_picking_sort", "enable"), &Viewport::set_physics_object_picking_sort);
	ClassDB::bind_method(D_METHOD("get_physics_object_picking_sort"), &Viewport::get_physics_object_picking_sort);
	ClassDB::bind_method(D_METHOD("set_physics_object_picking_first_only", "enable"), &Viewport::set_physics_object_picking_first_only);
	ClassDB::bind_method(D_METHOD("get_physics_object_picking_first_only"), &Viewport::get_physics_object_picking_first_only);
#endif // !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)

	ClassDB::bind_method(D_METHOD("get_viewport_rid"), &Viewport::get_viewport_rid);
	ClassDB::bind_method(D_METHOD("push_text_input", "text"), &Viewport::push_text_input);
	ClassDB::bind_method(D_METHOD("push_input", "event", "in_local_coords"), &Viewport::push_input, DEFVAL(false));
#ifndef DISABLE_DEPRECATED
	ClassDB::bind_method(D_METHOD("push_unhandled_input", "event", "in_local_coords"), &Viewport::push_unhandled_input, DEFVAL(false));
#endif // DISABLE_DEPRECATED
	ClassDB::bind_method(D_METHOD("notify_mouse_entered"), &Viewport::notify_mouse_entered);
	ClassDB::bind_method(D_METHOD("notify_mouse_exited"), &Viewport::notify_mouse_exited);

	ClassDB::bind_method(D_METHOD("get_mouse_position"), &Viewport::get_mouse_position);
	ClassDB::bind_method(D_METHOD("warp_mouse", "position"), &Viewport::warp_mouse);
	ClassDB::bind_method(D_METHOD("update_mouse_cursor_state"), &Viewport::update_mouse_cursor_state);

	ClassDB::bind_method(D_METHOD("gui_cancel_drag"), &Viewport::gui_cancel_drag);
	ClassDB::bind_method(D_METHOD("gui_get_drag_data"), &Viewport::gui_get_drag_data);
	ClassDB::bind_method(D_METHOD("gui_get_drag_description"), &Viewport::gui_get_drag_description);
	ClassDB::bind_method(D_METHOD("gui_set_drag_description", "description"), &Viewport::gui_set_drag_description);
	ClassDB::bind_method(D_METHOD("gui_is_dragging"), &Viewport::gui_is_dragging);
	ClassDB::bind_method(D_METHOD("gui_is_drag_successful"), &Viewport::gui_is_drag_successful);

	ClassDB::bind_method(D_METHOD("gui_release_focus"), &Viewport::gui_release_focus);
	ClassDB::bind_method(D_METHOD("gui_get_focus_owner"), &Viewport::gui_get_focus_owner);
	ClassDB::bind_method(D_METHOD("gui_get_hovered_control"), &Viewport::gui_get_hovered_control);

	ClassDB::bind_method(D_METHOD("set_disable_input", "disable"), &Viewport::set_disable_input);
	ClassDB::bind_method(D_METHOD("is_input_disabled"), &Viewport::is_input_disabled);

	ClassDB::bind_method(D_METHOD("_gui_remove_focus_for_window"), &Viewport::_gui_remove_focus_for_window);

	ClassDB::bind_method(D_METHOD("set_positional_shadow_atlas_size", "size"), &Viewport::set_positional_shadow_atlas_size);
	ClassDB::bind_method(D_METHOD("get_positional_shadow_atlas_size"), &Viewport::get_positional_shadow_atlas_size);

	ClassDB::bind_method(D_METHOD("set_positional_shadow_atlas_16_bits", "enable"), &Viewport::set_positional_shadow_atlas_16_bits);
	ClassDB::bind_method(D_METHOD("get_positional_shadow_atlas_16_bits"), &Viewport::get_positional_shadow_atlas_16_bits);

	ClassDB::bind_method(D_METHOD("set_snap_controls_to_pixels", "enabled"), &Viewport::set_snap_controls_to_pixels);
	ClassDB::bind_method(D_METHOD("is_snap_controls_to_pixels_enabled"), &Viewport::is_snap_controls_to_pixels_enabled);

	ClassDB::bind_method(D_METHOD("set_snap_2d_transforms_to_pixel", "enabled"), &Viewport::set_snap_2d_transforms_to_pixel);
	ClassDB::bind_method(D_METHOD("is_snap_2d_transforms_to_pixel_enabled"), &Viewport::is_snap_2d_transforms_to_pixel_enabled);

	ClassDB::bind_method(D_METHOD("set_snap_2d_vertices_to_pixel", "enabled"), &Viewport::set_snap_2d_vertices_to_pixel);
	ClassDB::bind_method(D_METHOD("is_snap_2d_vertices_to_pixel_enabled"), &Viewport::is_snap_2d_vertices_to_pixel_enabled);

	ClassDB::bind_method(D_METHOD("set_positional_shadow_atlas_quadrant_subdiv", "quadrant", "subdiv"), &Viewport::set_positional_shadow_atlas_quadrant_subdiv);
	ClassDB::bind_method(D_METHOD("get_positional_shadow_atlas_quadrant_subdiv", "quadrant"), &Viewport::get_positional_shadow_atlas_quadrant_subdiv);

	ClassDB::bind_method(D_METHOD("set_input_as_handled"), &Viewport::set_input_as_handled);
	ClassDB::bind_method(D_METHOD("is_input_handled"), &Viewport::is_input_handled);

	ClassDB::bind_method(D_METHOD("set_handle_input_locally", "enable"), &Viewport::set_handle_input_locally);
	ClassDB::bind_method(D_METHOD("is_handling_input_locally"), &Viewport::is_handling_input_locally);

	ClassDB::bind_method(D_METHOD("set_default_canvas_item_texture_filter", "mode"), &Viewport::set_default_canvas_item_texture_filter);
	ClassDB::bind_method(D_METHOD("get_default_canvas_item_texture_filter"), &Viewport::get_default_canvas_item_texture_filter);

	ClassDB::bind_method(D_METHOD("set_embedding_subwindows", "enable"), &Viewport::set_embedding_subwindows);
	ClassDB::bind_method(D_METHOD("is_embedding_subwindows"), &Viewport::is_embedding_subwindows);
	ClassDB::bind_method(D_METHOD("get_embedded_subwindows"), &Viewport::get_embedded_subwindows);

	ClassDB::bind_method(D_METHOD("set_drag_threshold", "threshold"), &Viewport::set_drag_threshold);
	ClassDB::bind_method(D_METHOD("get_drag_threshold"), &Viewport::get_drag_threshold);

	ClassDB::bind_method(D_METHOD("set_canvas_cull_mask", "mask"), &Viewport::set_canvas_cull_mask);
	ClassDB::bind_method(D_METHOD("get_canvas_cull_mask"), &Viewport::get_canvas_cull_mask);

	ClassDB::bind_method(D_METHOD("set_canvas_cull_mask_bit", "layer", "enable"), &Viewport::set_canvas_cull_mask_bit);
	ClassDB::bind_method(D_METHOD("get_canvas_cull_mask_bit", "layer"), &Viewport::get_canvas_cull_mask_bit);

	ClassDB::bind_method(D_METHOD("set_default_canvas_item_texture_repeat", "mode"), &Viewport::set_default_canvas_item_texture_repeat);
	ClassDB::bind_method(D_METHOD("get_default_canvas_item_texture_repeat"), &Viewport::get_default_canvas_item_texture_repeat);

	ClassDB::bind_method(D_METHOD("set_sdf_oversize", "oversize"), &Viewport::set_sdf_oversize);
	ClassDB::bind_method(D_METHOD("get_sdf_oversize"), &Viewport::get_sdf_oversize);

	ClassDB::bind_method(D_METHOD("set_sdf_scale", "scale"), &Viewport::set_sdf_scale);
	ClassDB::bind_method(D_METHOD("get_sdf_scale"), &Viewport::get_sdf_scale);

	ClassDB::bind_method(D_METHOD("set_mesh_lod_threshold", "pixels"), &Viewport::set_mesh_lod_threshold);
	ClassDB::bind_method(D_METHOD("set_gpu_driven_enabled", "enabled"), &Viewport::set_gpu_driven_enabled);
	ClassDB::bind_method(D_METHOD("is_gpu_driven_enabled"), &Viewport::is_gpu_driven_enabled);
	ClassDB::bind_method(D_METHOD("set_gpu_driven_quality", "quality"), &Viewport::set_gpu_driven_quality);
	ClassDB::bind_method(D_METHOD("get_gpu_driven_quality"), &Viewport::get_gpu_driven_quality);
	ClassDB::bind_method(D_METHOD("set_virtual_geometry_enabled", "enabled"), &Viewport::set_virtual_geometry_enabled);
	ClassDB::bind_method(D_METHOD("is_virtual_geometry_enabled"), &Viewport::is_virtual_geometry_enabled);
	ClassDB::bind_method(D_METHOD("set_virtual_geometry_error_threshold", "pixels"), &Viewport::set_virtual_geometry_error_threshold);
	ClassDB::bind_method(D_METHOD("get_virtual_geometry_error_threshold"), &Viewport::get_virtual_geometry_error_threshold);
	ClassDB::bind_method(D_METHOD("set_virtual_geometry_shadow_error_threshold", "texels"), &Viewport::set_virtual_geometry_shadow_error_threshold);
	ClassDB::bind_method(D_METHOD("get_virtual_geometry_shadow_error_threshold"), &Viewport::get_virtual_geometry_shadow_error_threshold);
	ClassDB::bind_method(D_METHOD("get_mesh_lod_threshold"), &Viewport::get_mesh_lod_threshold);

#if !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)
	ClassDB::bind_method(D_METHOD("_process_picking"), &Viewport::_process_picking);
#endif // !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)

#ifndef _2D_DISABLED
	ClassDB::bind_method(D_METHOD("set_as_audio_listener_2d", "enable"), &Viewport::set_as_audio_listener_2d);
	ClassDB::bind_method(D_METHOD("is_audio_listener_2d"), &Viewport::is_audio_listener_2d);
	ClassDB::bind_method(D_METHOD("get_audio_listener_2d"), &Viewport::get_audio_listener_2d);
	ClassDB::bind_method(D_METHOD("get_camera_2d"), &Viewport::get_camera_2d);
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
	ClassDB::bind_method(D_METHOD("set_world_3d", "world_3d"), &Viewport::set_world_3d);
	ClassDB::bind_method(D_METHOD("get_world_3d"), &Viewport::get_world_3d);
	ClassDB::bind_method(D_METHOD("find_world_3d"), &Viewport::find_world_3d);

	ClassDB::bind_method(D_METHOD("set_use_own_world_3d", "enable"), &Viewport::set_use_own_world_3d);
	ClassDB::bind_method(D_METHOD("is_using_own_world_3d"), &Viewport::is_using_own_world_3d);

	ClassDB::bind_method(D_METHOD("get_audio_listener_3d"), &Viewport::get_audio_listener_3d);
	ClassDB::bind_method(D_METHOD("get_camera_3d"), &Viewport::get_camera_3d);
	ClassDB::bind_method(D_METHOD("set_as_audio_listener_3d", "enable"), &Viewport::set_as_audio_listener_3d);
	ClassDB::bind_method(D_METHOD("is_audio_listener_3d"), &Viewport::is_audio_listener_3d);

	ClassDB::bind_method(D_METHOD("set_disable_3d", "disable"), &Viewport::set_disable_3d);
	ClassDB::bind_method(D_METHOD("is_3d_disabled"), &Viewport::is_3d_disabled);

#ifndef XR_DISABLED
	ClassDB::bind_method(D_METHOD("set_use_xr", "use"), &Viewport::set_use_xr);
	ClassDB::bind_method(D_METHOD("is_using_xr"), &Viewport::is_using_xr);
#endif // XR_DISABLED

	ClassDB::bind_method(D_METHOD("set_scaling_3d_mode", "scaling_3d_mode"), &Viewport::set_scaling_3d_mode);
	ClassDB::bind_method(D_METHOD("get_scaling_3d_mode"), &Viewport::get_scaling_3d_mode);

	ClassDB::bind_method(D_METHOD("set_scaling_3d_scale", "scale"), &Viewport::set_scaling_3d_scale);
	ClassDB::bind_method(D_METHOD("get_scaling_3d_scale"), &Viewport::get_scaling_3d_scale);

	ClassDB::bind_method(D_METHOD("set_scaling_3d_dynamic", "enabled"), &Viewport::set_scaling_3d_dynamic);
	ClassDB::bind_method(D_METHOD("is_scaling_3d_dynamic"), &Viewport::is_scaling_3d_dynamic);
	ClassDB::bind_method(D_METHOD("set_scaling_3d_dynamic_target_fps", "fps"), &Viewport::set_scaling_3d_dynamic_target_fps);
	ClassDB::bind_method(D_METHOD("get_scaling_3d_dynamic_target_fps"), &Viewport::get_scaling_3d_dynamic_target_fps);
	ClassDB::bind_method(D_METHOD("set_scaling_3d_dynamic_min_scale", "scale"), &Viewport::set_scaling_3d_dynamic_min_scale);
	ClassDB::bind_method(D_METHOD("get_scaling_3d_dynamic_min_scale"), &Viewport::get_scaling_3d_dynamic_min_scale);
	ClassDB::bind_method(D_METHOD("set_scaling_3d_dynamic_max_scale", "scale"), &Viewport::set_scaling_3d_dynamic_max_scale);
	ClassDB::bind_method(D_METHOD("get_scaling_3d_dynamic_max_scale"), &Viewport::get_scaling_3d_dynamic_max_scale);
	ClassDB::bind_method(D_METHOD("set_scaling_3d_dynamic_step", "step"), &Viewport::set_scaling_3d_dynamic_step);
	ClassDB::bind_method(D_METHOD("get_scaling_3d_dynamic_step"), &Viewport::get_scaling_3d_dynamic_step);
	ClassDB::bind_method(D_METHOD("set_scaling_3d_dynamic_remember", "enabled"), &Viewport::set_scaling_3d_dynamic_remember);
	ClassDB::bind_method(D_METHOD("is_scaling_3d_dynamic_remember"), &Viewport::is_scaling_3d_dynamic_remember);
	ClassDB::bind_method(D_METHOD("get_scaling_3d_effective_scale"), &Viewport::get_scaling_3d_effective_scale);
	ClassDB::bind_method(D_METHOD("get_scaling_3d_dynamic_state"), &Viewport::get_scaling_3d_dynamic_state);
	ClassDB::bind_method(D_METHOD("get_scaling_3d_dynamic_source"), &Viewport::get_scaling_3d_dynamic_source);

	ClassDB::bind_method(D_METHOD("set_fsr_sharpness", "fsr_sharpness"), &Viewport::set_fsr_sharpness);
	ClassDB::bind_method(D_METHOD("get_fsr_sharpness"), &Viewport::get_fsr_sharpness);
	ClassDB::bind_method(D_METHOD("set_dlss_ray_reconstruction", "enabled"), &Viewport::set_dlss_ray_reconstruction);
	ClassDB::bind_method(D_METHOD("is_dlss_ray_reconstruction_enabled"), &Viewport::is_dlss_ray_reconstruction_enabled);
	ClassDB::bind_method(D_METHOD("set_dlss_quality", "quality"), &Viewport::set_dlss_quality);
	ClassDB::bind_method(D_METHOD("get_dlss_quality"), &Viewport::get_dlss_quality);
	ClassDB::bind_method(D_METHOD("set_scaling_3d_history_scale", "scale"), &Viewport::set_scaling_3d_history_scale);
	ClassDB::bind_method(D_METHOD("get_scaling_3d_history_scale"), &Viewport::get_scaling_3d_history_scale);

	ClassDB::bind_method(D_METHOD("set_fsr3_quality", "quality"), &Viewport::set_fsr3_quality);
	ClassDB::bind_method(D_METHOD("get_fsr3_quality"), &Viewport::get_fsr3_quality);
	ClassDB::bind_method(D_METHOD("set_dlss_frame_generation", "mode"), &Viewport::set_dlss_frame_generation);
	ClassDB::bind_method(D_METHOD("get_dlss_frame_generation"), &Viewport::get_dlss_frame_generation);
	ClassDB::bind_method(D_METHOD("set_fsr3_frame_generation", "mode"), &Viewport::set_fsr3_frame_generation);
	ClassDB::bind_method(D_METHOD("get_fsr3_frame_generation"), &Viewport::get_fsr3_frame_generation);
	ClassDB::bind_method(D_METHOD("reset_temporal_history"), &Viewport::reset_temporal_history);

	ClassDB::bind_method(D_METHOD("set_texture_mipmap_bias", "texture_mipmap_bias"), &Viewport::set_texture_mipmap_bias);
	ClassDB::bind_method(D_METHOD("get_texture_mipmap_bias"), &Viewport::get_texture_mipmap_bias);

	ClassDB::bind_method(D_METHOD("set_anisotropic_filtering_level", "anisotropic_filtering_level"), &Viewport::set_anisotropic_filtering_level);
	ClassDB::bind_method(D_METHOD("get_anisotropic_filtering_level"), &Viewport::get_anisotropic_filtering_level);

	ClassDB::bind_method(D_METHOD("set_vrs_mode", "mode"), &Viewport::set_vrs_mode);
	ClassDB::bind_method(D_METHOD("get_vrs_mode"), &Viewport::get_vrs_mode);

	ClassDB::bind_method(D_METHOD("set_vrs_update_mode", "mode"), &Viewport::set_vrs_update_mode);
	ClassDB::bind_method(D_METHOD("get_vrs_update_mode"), &Viewport::get_vrs_update_mode);

	ClassDB::bind_method(D_METHOD("set_vrs_texture", "texture"), &Viewport::set_vrs_texture);
	ClassDB::bind_method(D_METHOD("get_vrs_texture"), &Viewport::get_vrs_texture);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "disable_3d"), "set_disable_3d", "is_3d_disabled");
#ifndef XR_DISABLED
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_xr"), "set_use_xr", "is_using_xr");
#endif // XR_DISABLED
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "own_world_3d"), "set_use_own_world_3d", "is_using_own_world_3d");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "world_3d", PROPERTY_HINT_RESOURCE_TYPE, World3D::get_class_static()), "set_world_3d", "get_world_3d");
#endif // _3D_DISABLED
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "world_2d", PROPERTY_HINT_RESOURCE_TYPE, World2D::get_class_static(), PROPERTY_USAGE_NONE), "set_world_2d", "get_world_2d");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "transparent_bg"), "set_transparent_background", "has_transparent_background");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "handle_input_locally"), "set_handle_input_locally", "is_handling_input_locally");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "snap_2d_transforms_to_pixel"), "set_snap_2d_transforms_to_pixel", "is_snap_2d_transforms_to_pixel_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "snap_2d_vertices_to_pixel"), "set_snap_2d_vertices_to_pixel", "is_snap_2d_vertices_to_pixel_enabled");
	ADD_GROUP("Rendering", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "msaa_2d", PROPERTY_HINT_ENUM, String::utf8("Disabled (Fastest),2× (Average),4× (Slow),8× (Slowest)")), "set_msaa_2d", "get_msaa_2d");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "msaa_3d", PROPERTY_HINT_ENUM, String::utf8("Disabled (Fastest),2× (Average),4× (Slow),8× (Slowest)")), "set_msaa_3d", "get_msaa_3d");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "screen_space_aa", PROPERTY_HINT_ENUM, "Disabled (Fastest),FXAA (Fast),SMAA (Average)"), "set_screen_space_aa", "get_screen_space_aa");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_taa"), "set_use_taa", "is_using_taa");
	ADD_GROUP("Raytracing", "raytracing_");
	ADD_PROPERTYI(PropertyInfo(Variant::INT, "raytracing_shadows", PROPERTY_HINT_ENUM, "Off,Low,Medium,High,Ultra"), "set_raytracing_quality", "get_raytracing_quality", RAYTRACING_SHADOWS);
	ADD_PROPERTYI(PropertyInfo(Variant::INT, "raytracing_ambient_occlusion", PROPERTY_HINT_ENUM, "Off,Low,Medium,High,Ultra"), "set_raytracing_quality", "get_raytracing_quality", RAYTRACING_AMBIENT_OCCLUSION);
	ADD_PROPERTYI(PropertyInfo(Variant::INT, "raytracing_reflections", PROPERTY_HINT_ENUM, "Off,Low,Medium,High,Ultra"), "set_raytracing_quality", "get_raytracing_quality", RAYTRACING_REFLECTIONS);
	ADD_PROPERTYI(PropertyInfo(Variant::INT, "raytracing_global_illumination", PROPERTY_HINT_ENUM, "Off,Low,Medium,High,Ultra"), "set_raytracing_quality", "get_raytracing_quality", RAYTRACING_GLOBAL_ILLUMINATION);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shadow_clipmap_quality", PROPERTY_HINT_ENUM, "Off,Low,Medium,High,Ultra"), "set_shadow_clipmap_quality", "get_shadow_clipmap_quality");
	ADD_GROUP("", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_debanding"), "set_use_debanding", "is_using_debanding");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_occlusion_culling"), "set_use_occlusion_culling", "is_using_occlusion_culling");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mesh_lod_threshold", PROPERTY_HINT_RANGE, "0,1024,0.1"), "set_mesh_lod_threshold", "get_mesh_lod_threshold");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "gpu_driven_enabled"), "set_gpu_driven_enabled", "is_gpu_driven_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "gpu_driven_quality", PROPERTY_HINT_ENUM, "Frustum,Occlusion,Maximum Culling"), "set_gpu_driven_quality", "get_gpu_driven_quality");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "virtual_geometry_enabled"), "set_virtual_geometry_enabled", "is_virtual_geometry_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "virtual_geometry_error_threshold", PROPERTY_HINT_RANGE, "0.1,32,0.05,or_greater"), "set_virtual_geometry_error_threshold", "get_virtual_geometry_error_threshold");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "virtual_geometry_shadow_error_threshold", PROPERTY_HINT_RANGE, "0.1,32,0.05,or_greater"), "set_virtual_geometry_shadow_error_threshold", "get_virtual_geometry_shadow_error_threshold");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "debug_draw", PROPERTY_HINT_ENUM, "Disabled,Unshaded,Lighting,Overdraw,Wireframe,Normal Buffer,VoxelGI Albedo,VoxelGI Lighting,VoxelGI Emission,Shadow Atlas,Directional Shadow Map,Scene Luminance,SSAO,SSIL,Directional Shadow Splits,Decal Atlas,SDFGI Cascades,SDFGI Probes,VoxelGI/SDFGI Buffer,Disable Mesh LOD,OmniLight3D Cluster,SpotLight3D Cluster,Decal Cluster,ReflectionProbe Cluster,Occlusion Culling Buffer,Motion Vectors,Internal Buffer,AreaLight3D Cluster,AreaLight3D Atlas"), "set_debug_draw", "get_debug_draw");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_hdr_2d"), "set_use_hdr_2d", "is_using_hdr_2d");

#ifndef _3D_DISABLED
	ADD_GROUP("Scaling 3D", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "scaling_3d_mode", PROPERTY_HINT_ENUM, "Nearest (Fastest):5,Bilinear (Fastest):0,FSR 1.0 (Fast):1,FSR 2.2 (Slow):2,FSR 3.1 (Slow):7,MetalFX (Spatial - Fast):3,MetalFX (Temporal - Slow):4,DLSS (NVIDIA - Slow):6"), "set_scaling_3d_mode", "get_scaling_3d_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scaling_3d_scale", PROPERTY_HINT_RANGE, "0.1,2.0,0.0001"), "set_scaling_3d_scale", "get_scaling_3d_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scaling_3d_history_scale", PROPERTY_HINT_RANGE, "1.0,2.0,0.01"), "set_scaling_3d_history_scale", "get_scaling_3d_history_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "texture_mipmap_bias", PROPERTY_HINT_RANGE, "-2,2,0.001"), "set_texture_mipmap_bias", "get_texture_mipmap_bias");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "anisotropic_filtering_level", PROPERTY_HINT_ENUM, String::utf8("Disabled (Fastest),2× (Faster),4× (Fast),8× (Average),16x (Slow)")), "set_anisotropic_filtering_level", "get_anisotropic_filtering_level");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fsr_sharpness", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_fsr_sharpness", "get_fsr_sharpness");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "dlss_quality", PROPERTY_HINT_ENUM, "DLAA,Quality,Balanced,Performance,Ultra Performance"), "set_dlss_quality", "get_dlss_quality");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "fsr3_quality", PROPERTY_HINT_ENUM, "Native AA,Quality,Balanced,Performance,Ultra Performance"), "set_fsr3_quality", "get_fsr3_quality");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "dlss_ray_reconstruction"), "set_dlss_ray_reconstruction", "is_dlss_ray_reconstruction_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "dlss_frame_generation", PROPERTY_HINT_ENUM, "Disabled,2x"), "set_dlss_frame_generation", "get_dlss_frame_generation");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "fsr3_frame_generation", PROPERTY_HINT_ENUM, "Disabled,2x"), "set_fsr3_frame_generation", "get_fsr3_frame_generation");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "scaling_3d_dynamic"), "set_scaling_3d_dynamic", "is_scaling_3d_dynamic");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scaling_3d_dynamic_target_fps", PROPERTY_HINT_RANGE, "10,360,1,or_greater,suffix:FPS"), "set_scaling_3d_dynamic_target_fps", "get_scaling_3d_dynamic_target_fps");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scaling_3d_dynamic_min_scale", PROPERTY_HINT_RANGE, "0.1,2.0,0.01"), "set_scaling_3d_dynamic_min_scale", "get_scaling_3d_dynamic_min_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scaling_3d_dynamic_max_scale", PROPERTY_HINT_RANGE, "0.1,2.0,0.01"), "set_scaling_3d_dynamic_max_scale", "get_scaling_3d_dynamic_max_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scaling_3d_dynamic_step", PROPERTY_HINT_RANGE, "0.01,0.25,0.01"), "set_scaling_3d_dynamic_step", "get_scaling_3d_dynamic_step");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "scaling_3d_dynamic_remember"), "set_scaling_3d_dynamic_remember", "is_scaling_3d_dynamic_remember");
	ADD_GROUP("Variable Rate Shading", "vrs_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "vrs_mode", PROPERTY_HINT_ENUM, "Disabled,Texture,XR"), "set_vrs_mode", "get_vrs_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "vrs_update_mode", PROPERTY_HINT_ENUM, "Disabled,Once,Always"), "set_vrs_update_mode", "get_vrs_update_mode");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "vrs_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_vrs_texture", "get_vrs_texture");
#endif
	ADD_GROUP("Canvas Items", "canvas_item_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "canvas_item_default_texture_filter", PROPERTY_HINT_ENUM, "Nearest,Linear,Linear Mipmap,Nearest Mipmap,Inherit"), "set_default_canvas_item_texture_filter", "get_default_canvas_item_texture_filter");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "canvas_item_default_texture_repeat", PROPERTY_HINT_ENUM, "Disabled,Enabled,Mirror,Inherit"), "set_default_canvas_item_texture_repeat", "get_default_canvas_item_texture_repeat");
	ADD_GROUP("Audio Listener", "audio_listener_");
#ifndef _2D_DISABLED
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "audio_listener_enable_2d"), "set_as_audio_listener_2d", "is_audio_listener_2d");
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "audio_listener_enable_3d"), "set_as_audio_listener_3d", "is_audio_listener_3d");
#endif // _3D_DISABLED
#if !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)
	ADD_GROUP("Physics", "physics_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "physics_object_picking"), "set_physics_object_picking", "get_physics_object_picking");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "physics_object_picking_sort"), "set_physics_object_picking_sort", "get_physics_object_picking_sort");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "physics_object_picking_first_only"), "set_physics_object_picking_first_only", "get_physics_object_picking_first_only");
#endif // !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)
	ADD_GROUP("GUI", "gui_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "gui_disable_input"), "set_disable_input", "is_input_disabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "gui_snap_controls_to_pixels"), "set_snap_controls_to_pixels", "is_snap_controls_to_pixels_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "gui_embed_subwindows"), "set_embedding_subwindows", "is_embedding_subwindows");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "gui_drag_threshold"), "set_drag_threshold", "get_drag_threshold");
	ADD_GROUP("SDF", "sdf_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sdf_oversize", PROPERTY_HINT_ENUM, "100%,120%,150%,200%"), "set_sdf_oversize", "get_sdf_oversize");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sdf_scale", PROPERTY_HINT_ENUM, "100%,50%,25%"), "set_sdf_scale", "get_sdf_scale");
	ADD_GROUP("Positional Shadow Atlas", "positional_shadow_atlas_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "positional_shadow_atlas_size"), "set_positional_shadow_atlas_size", "get_positional_shadow_atlas_size");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "positional_shadow_atlas_16_bits"), "set_positional_shadow_atlas_16_bits", "get_positional_shadow_atlas_16_bits");
	ADD_PROPERTYI(PropertyInfo(Variant::INT, "positional_shadow_atlas_quad_0", PROPERTY_HINT_ENUM, "Disabled,1 Shadow,4 Shadows,16 Shadows,64 Shadows,256 Shadows,1024 Shadows"), "set_positional_shadow_atlas_quadrant_subdiv", "get_positional_shadow_atlas_quadrant_subdiv", 0);
	ADD_PROPERTYI(PropertyInfo(Variant::INT, "positional_shadow_atlas_quad_1", PROPERTY_HINT_ENUM, "Disabled,1 Shadow,4 Shadows,16 Shadows,64 Shadows,256 Shadows,1024 Shadows"), "set_positional_shadow_atlas_quadrant_subdiv", "get_positional_shadow_atlas_quadrant_subdiv", 1);
	ADD_PROPERTYI(PropertyInfo(Variant::INT, "positional_shadow_atlas_quad_2", PROPERTY_HINT_ENUM, "Disabled,1 Shadow,4 Shadows,16 Shadows,64 Shadows,256 Shadows,1024 Shadows"), "set_positional_shadow_atlas_quadrant_subdiv", "get_positional_shadow_atlas_quadrant_subdiv", 2);
	ADD_PROPERTYI(PropertyInfo(Variant::INT, "positional_shadow_atlas_quad_3", PROPERTY_HINT_ENUM, "Disabled,1 Shadow,4 Shadows,16 Shadows,64 Shadows,256 Shadows,1024 Shadows"), "set_positional_shadow_atlas_quadrant_subdiv", "get_positional_shadow_atlas_quadrant_subdiv", 3);
	ADD_PROPERTY(PropertyInfo(Variant::TRANSFORM2D, "canvas_transform", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_canvas_transform", "get_canvas_transform");
	ADD_PROPERTY(PropertyInfo(Variant::TRANSFORM2D, "global_canvas_transform", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_global_canvas_transform", "get_global_canvas_transform");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "canvas_cull_mask", PROPERTY_HINT_LAYERS_2D_RENDER), "set_canvas_cull_mask", "get_canvas_cull_mask");

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "oversampling"), "set_use_oversampling", "is_using_oversampling");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "oversampling_override", PROPERTY_HINT_RANGE, "0,16,0.0001,or_greater"), "set_oversampling_override", "get_oversampling_override");

	ADD_SIGNAL(MethodInfo("size_changed"));
	ADD_SIGNAL(MethodInfo("scaling_3d_effective_scale_changed", PropertyInfo(Variant::FLOAT, "scale")));
	ADD_SIGNAL(MethodInfo("gui_focus_changed", PropertyInfo(Variant::OBJECT, "node", PROPERTY_HINT_RESOURCE_TYPE, Control::get_class_static())));

	BIND_ENUM_CONSTANT(SHADOW_ATLAS_QUADRANT_SUBDIV_DISABLED);
	BIND_ENUM_CONSTANT(SHADOW_ATLAS_QUADRANT_SUBDIV_1);
	BIND_ENUM_CONSTANT(SHADOW_ATLAS_QUADRANT_SUBDIV_4);
	BIND_ENUM_CONSTANT(SHADOW_ATLAS_QUADRANT_SUBDIV_16);
	BIND_ENUM_CONSTANT(SHADOW_ATLAS_QUADRANT_SUBDIV_64);
	BIND_ENUM_CONSTANT(SHADOW_ATLAS_QUADRANT_SUBDIV_256);
	BIND_ENUM_CONSTANT(SHADOW_ATLAS_QUADRANT_SUBDIV_1024);
	BIND_ENUM_CONSTANT(SHADOW_ATLAS_QUADRANT_SUBDIV_MAX);

	BIND_ENUM_CONSTANT(SCALING_3D_MODE_BILINEAR);
	BIND_ENUM_CONSTANT(SCALING_3D_MODE_FSR);
	BIND_ENUM_CONSTANT(SCALING_3D_MODE_FSR2);
	BIND_ENUM_CONSTANT(SCALING_3D_MODE_METALFX_SPATIAL);
	BIND_ENUM_CONSTANT(SCALING_3D_MODE_METALFX_TEMPORAL);
	BIND_ENUM_CONSTANT(SCALING_3D_MODE_NEAREST);
	BIND_ENUM_CONSTANT(SCALING_3D_MODE_DLSS);
	BIND_ENUM_CONSTANT(SCALING_3D_MODE_FSR3);
	BIND_ENUM_CONSTANT(SCALING_3D_MODE_MAX);

	BIND_ENUM_CONSTANT(GPU_DRIVEN_QUALITY_FRUSTUM);
	BIND_ENUM_CONSTANT(GPU_DRIVEN_QUALITY_OCCLUSION);
	BIND_ENUM_CONSTANT(GPU_DRIVEN_QUALITY_MAX_CULLING);
	BIND_ENUM_CONSTANT(GPU_DRIVEN_QUALITY_MAX);

	BIND_ENUM_CONSTANT(DLSS_QUALITY_DLAA);
	BIND_ENUM_CONSTANT(DLSS_QUALITY_QUALITY);
	BIND_ENUM_CONSTANT(DLSS_QUALITY_BALANCED);
	BIND_ENUM_CONSTANT(DLSS_QUALITY_PERFORMANCE);
	BIND_ENUM_CONSTANT(DLSS_QUALITY_ULTRA_PERFORMANCE);
	BIND_ENUM_CONSTANT(DLSS_QUALITY_MAX);

	BIND_ENUM_CONSTANT(FSR3_QUALITY_NATIVE_AA);
	BIND_ENUM_CONSTANT(FSR3_QUALITY_QUALITY);
	BIND_ENUM_CONSTANT(FSR3_QUALITY_BALANCED);
	BIND_ENUM_CONSTANT(FSR3_QUALITY_PERFORMANCE);
	BIND_ENUM_CONSTANT(FSR3_QUALITY_ULTRA_PERFORMANCE);
	BIND_ENUM_CONSTANT(FSR3_QUALITY_MAX);

	BIND_ENUM_CONSTANT(DLSS_FRAME_GENERATION_DISABLED);
	BIND_ENUM_CONSTANT(DLSS_FRAME_GENERATION_2X);
	BIND_ENUM_CONSTANT(DLSS_FRAME_GENERATION_MAX);

	BIND_ENUM_CONSTANT(FSR3_FRAME_GENERATION_DISABLED);
	BIND_ENUM_CONSTANT(FSR3_FRAME_GENERATION_2X);
	BIND_ENUM_CONSTANT(FSR3_FRAME_GENERATION_MAX);

	BIND_ENUM_CONSTANT(SCALING_3D_DYNAMIC_STATE_OFF);
	BIND_ENUM_CONSTANT(SCALING_3D_DYNAMIC_STATE_STARTING);
	BIND_ENUM_CONSTANT(SCALING_3D_DYNAMIC_STATE_ADJUSTING);
	BIND_ENUM_CONSTANT(SCALING_3D_DYNAMIC_STATE_STABLE);
	BIND_ENUM_CONSTANT(SCALING_3D_DYNAMIC_STATE_CPU_LIMITED);
	BIND_ENUM_CONSTANT(SCALING_3D_DYNAMIC_STATE_AT_MIN_SCALE);
	BIND_ENUM_CONSTANT(SCALING_3D_DYNAMIC_STATE_MAX);

	BIND_ENUM_CONSTANT(SCALING_3D_DYNAMIC_SOURCE_NONE);
	BIND_ENUM_CONSTANT(SCALING_3D_DYNAMIC_SOURCE_GPU_TIME);
	BIND_ENUM_CONSTANT(SCALING_3D_DYNAMIC_SOURCE_FRAME_TIME);
	BIND_ENUM_CONSTANT(SCALING_3D_DYNAMIC_SOURCE_MAX);

	BIND_ENUM_CONSTANT(MSAA_DISABLED);
	BIND_ENUM_CONSTANT(MSAA_2X);
	BIND_ENUM_CONSTANT(MSAA_4X);
	BIND_ENUM_CONSTANT(MSAA_8X);
	BIND_ENUM_CONSTANT(MSAA_MAX);

	BIND_ENUM_CONSTANT(ANISOTROPY_DISABLED);
	BIND_ENUM_CONSTANT(ANISOTROPY_2X);
	BIND_ENUM_CONSTANT(ANISOTROPY_4X);
	BIND_ENUM_CONSTANT(ANISOTROPY_8X);
	BIND_ENUM_CONSTANT(ANISOTROPY_16X);
	BIND_ENUM_CONSTANT(ANISOTROPY_MAX);

	BIND_ENUM_CONSTANT(SCREEN_SPACE_AA_DISABLED);
	BIND_ENUM_CONSTANT(SCREEN_SPACE_AA_FXAA);
	BIND_ENUM_CONSTANT(SCREEN_SPACE_AA_SMAA);
	BIND_ENUM_CONSTANT(SCREEN_SPACE_AA_MAX);

	BIND_ENUM_CONSTANT(RAYTRACING_SHADOWS);
	BIND_ENUM_CONSTANT(RAYTRACING_AMBIENT_OCCLUSION);
	BIND_ENUM_CONSTANT(RAYTRACING_REFLECTIONS);
	BIND_ENUM_CONSTANT(RAYTRACING_GLOBAL_ILLUMINATION);
	BIND_ENUM_CONSTANT(RAYTRACING_FEATURE_MAX);

	BIND_ENUM_CONSTANT(RAYTRACING_QUALITY_OFF);
	BIND_ENUM_CONSTANT(RAYTRACING_QUALITY_LOW);
	BIND_ENUM_CONSTANT(RAYTRACING_QUALITY_MEDIUM);
	BIND_ENUM_CONSTANT(RAYTRACING_QUALITY_HIGH);
	BIND_ENUM_CONSTANT(RAYTRACING_QUALITY_ULTRA);
	BIND_ENUM_CONSTANT(RAYTRACING_QUALITY_MAX);

	BIND_ENUM_CONSTANT(SHADOW_CLIPMAP_QUALITY_OFF);
	BIND_ENUM_CONSTANT(SHADOW_CLIPMAP_QUALITY_LOW);
	BIND_ENUM_CONSTANT(SHADOW_CLIPMAP_QUALITY_MEDIUM);
	BIND_ENUM_CONSTANT(SHADOW_CLIPMAP_QUALITY_HIGH);
	BIND_ENUM_CONSTANT(SHADOW_CLIPMAP_QUALITY_ULTRA);
	BIND_ENUM_CONSTANT(SHADOW_CLIPMAP_QUALITY_MAX);

	BIND_ENUM_CONSTANT(RENDER_INFO_OBJECTS_IN_FRAME);
	BIND_ENUM_CONSTANT(RENDER_INFO_PRIMITIVES_IN_FRAME);
	BIND_ENUM_CONSTANT(RENDER_INFO_DRAW_CALLS_IN_FRAME);
	BIND_ENUM_CONSTANT(RENDER_INFO_MAX);

	BIND_ENUM_CONSTANT(RENDER_INFO_TYPE_VISIBLE);
	BIND_ENUM_CONSTANT(RENDER_INFO_TYPE_SHADOW);
	BIND_ENUM_CONSTANT(RENDER_INFO_TYPE_CANVAS);
	BIND_ENUM_CONSTANT(RENDER_INFO_TYPE_MAX);

	BIND_ENUM_CONSTANT(DEBUG_DRAW_DISABLED);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_UNSHADED);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_LIGHTING);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_OVERDRAW);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_WIREFRAME);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_NORMAL_BUFFER);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_VOXEL_GI_ALBEDO);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_VOXEL_GI_LIGHTING);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_VOXEL_GI_EMISSION);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_SHADOW_ATLAS);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_DIRECTIONAL_SHADOW_ATLAS);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_SCENE_LUMINANCE);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_SSAO);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_SSIL);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_PSSM_SPLITS);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_DECAL_ATLAS);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_SDFGI);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_SDFGI_PROBES);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_GI_BUFFER);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_DISABLE_LOD);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_CLUSTER_OMNI_LIGHTS);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_CLUSTER_SPOT_LIGHTS);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_CLUSTER_DECALS);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_CLUSTER_REFLECTION_PROBES);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_OCCLUDERS)
	BIND_ENUM_CONSTANT(DEBUG_DRAW_MOTION_VECTORS)
	BIND_ENUM_CONSTANT(DEBUG_DRAW_INTERNAL_BUFFER);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_CLUSTER_AREA_LIGHTS);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_AREA_LIGHT_ATLAS);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_VIRTUAL_GEOMETRY_CLUSTERS);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_VIRTUAL_GEOMETRY_LEVELS);
	BIND_ENUM_CONSTANT(DEBUG_DRAW_VIRTUAL_GEOMETRY_PAGES);

	BIND_ENUM_CONSTANT(DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_NEAREST);
	BIND_ENUM_CONSTANT(DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_LINEAR);
	BIND_ENUM_CONSTANT(DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS);
	BIND_ENUM_CONSTANT(DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS);
	BIND_ENUM_CONSTANT(DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_PARENT_NODE);
	BIND_ENUM_CONSTANT(DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_MAX);

	BIND_ENUM_CONSTANT(DEFAULT_CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	BIND_ENUM_CONSTANT(DEFAULT_CANVAS_ITEM_TEXTURE_REPEAT_ENABLED);
	BIND_ENUM_CONSTANT(DEFAULT_CANVAS_ITEM_TEXTURE_REPEAT_MIRROR);
	BIND_ENUM_CONSTANT(DEFAULT_CANVAS_ITEM_TEXTURE_REPEAT_PARENT_NODE);
	BIND_ENUM_CONSTANT(DEFAULT_CANVAS_ITEM_TEXTURE_REPEAT_MAX);

	BIND_ENUM_CONSTANT(SDF_OVERSIZE_100_PERCENT);
	BIND_ENUM_CONSTANT(SDF_OVERSIZE_120_PERCENT);
	BIND_ENUM_CONSTANT(SDF_OVERSIZE_150_PERCENT);
	BIND_ENUM_CONSTANT(SDF_OVERSIZE_200_PERCENT);
	BIND_ENUM_CONSTANT(SDF_OVERSIZE_MAX);

	BIND_ENUM_CONSTANT(SDF_SCALE_100_PERCENT);
	BIND_ENUM_CONSTANT(SDF_SCALE_50_PERCENT);
	BIND_ENUM_CONSTANT(SDF_SCALE_25_PERCENT);
	BIND_ENUM_CONSTANT(SDF_SCALE_MAX);

	BIND_ENUM_CONSTANT(VRS_DISABLED);
	BIND_ENUM_CONSTANT(VRS_TEXTURE);
	BIND_ENUM_CONSTANT(VRS_XR);
	BIND_ENUM_CONSTANT(VRS_MAX);

	BIND_ENUM_CONSTANT(VRS_UPDATE_DISABLED);
	BIND_ENUM_CONSTANT(VRS_UPDATE_ONCE);
	BIND_ENUM_CONSTANT(VRS_UPDATE_ALWAYS);
	BIND_ENUM_CONSTANT(VRS_UPDATE_MAX);
}

void Viewport::_validate_property(PropertyInfo &p_property) const {
	if (!Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	if (vrs_mode != VRS_TEXTURE && (p_property.name == "vrs_texture")) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	} else if (vrs_mode == VRS_DISABLED && (p_property.name == "vrs_update_mode")) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

Viewport::Viewport() {
	world_2d.instantiate();
	world_2d->register_viewport(this);

	viewport = RenderingServer::get_singleton()->viewport_create();
	texture_rid = RenderingServer::get_singleton()->viewport_get_texture(viewport);

	default_texture.instantiate();
	default_texture->vp = this;
	viewport_textures.insert(default_texture.ptr());
	default_texture->proxy = RS::get_singleton()->texture_proxy_create(texture_rid);

	canvas_layers.insert(nullptr); // This eases picking code (interpreted as the canvas of the Viewport).

	set_positional_shadow_atlas_size(positional_shadow_atlas_size);

	for (int i = 0; i < 4; i++) {
		positional_shadow_atlas_quadrant_subdiv[i] = SHADOW_ATLAS_QUADRANT_SUBDIV_MAX;
	}
	set_positional_shadow_atlas_quadrant_subdiv(0, SHADOW_ATLAS_QUADRANT_SUBDIV_4);
	set_positional_shadow_atlas_quadrant_subdiv(1, SHADOW_ATLAS_QUADRANT_SUBDIV_4);
	set_positional_shadow_atlas_quadrant_subdiv(2, SHADOW_ATLAS_QUADRANT_SUBDIV_16);
	set_positional_shadow_atlas_quadrant_subdiv(3, SHADOW_ATLAS_QUADRANT_SUBDIV_64);

	set_mesh_lod_threshold(mesh_lod_threshold);
	gpu_driven_enabled = GLOBAL_GET("rendering/gpu_driven/enabled");
	gpu_driven_quality = CLAMP((int)GLOBAL_GET("rendering/gpu_driven/quality"), 0, (int)GPU_DRIVEN_QUALITY_MAX - 1);
	RS::get_singleton()->viewport_set_gpu_driven(viewport, gpu_driven_enabled, RSE::ViewportGPUDrivenQuality(gpu_driven_quality));
	virtual_geometry_enabled = GLOBAL_GET("rendering/virtual_geometry/enabled");
	virtual_geometry_error_threshold = GLOBAL_GET("rendering/virtual_geometry/error_threshold");
	virtual_geometry_shadow_error_threshold = GLOBAL_GET("rendering/virtual_geometry/shadow_error_threshold");
	RS::get_singleton()->viewport_set_virtual_geometry(viewport, virtual_geometry_enabled, virtual_geometry_error_threshold, virtual_geometry_shadow_error_threshold);

	String id = itos(get_instance_id());
	input_group = "_vp_input" + id;
	unhandled_input_group = "_vp_unhandled_input" + id;
	shortcut_input_group = "_vp_shortcut_input" + id;
	unhandled_key_input_group = "_vp_unhandled_key_input" + id;

	// Window tooltip.

#ifndef _3D_DISABLED
	set_scaling_3d_mode((Viewport::Scaling3DMode)(int)GLOBAL_GET("rendering/scaling_3d/mode"));
	set_scaling_3d_scale(GLOBAL_GET("rendering/scaling_3d/scale"));
	set_scaling_3d_history_scale(GLOBAL_GET("rendering/scaling_3d/history_scale"));
	set_fsr_sharpness((float)GLOBAL_GET("rendering/scaling_3d/fsr_sharpness"));
	set_dlss_quality((DLSSQuality)(int)GLOBAL_GET("rendering/scaling_3d/dlss_quality"));
	set_fsr3_quality((FSR3Quality)(int)GLOBAL_GET("rendering/scaling_3d/fsr3_quality"));
	set_dlss_ray_reconstruction(GLOBAL_GET("rendering/scaling_3d/dlss_ray_reconstruction"));
	set_dlss_frame_generation((DLSSFrameGeneration)(int)GLOBAL_GET("rendering/scaling_3d/dlss_frame_generation"));
	set_fsr3_frame_generation((FSR3FrameGeneration)(int)GLOBAL_GET("rendering/scaling_3d/fsr3_frame_generation"));
	set_texture_mipmap_bias((float)GLOBAL_GET("rendering/textures/default_filters/texture_mipmap_bias"));
	set_anisotropic_filtering_level((Viewport::AnisotropicFiltering)(int)GLOBAL_GET("rendering/textures/default_filters/anisotropic_filtering_level"));
#endif // _3D_DISABLED

	set_sdf_oversize(sdf_oversize); // Set to server.

	// Physics interpolation mode for viewports is a special case.
	// Typically viewports will be housed within Controls,
	// and Controls default to PHYSICS_INTERPOLATION_MODE_OFF.
	// Viewports can thus inherit physics interpolation OFF, which is unexpected.
	// Setting to ON allows each viewport to have a fresh interpolation state.
	set_physics_interpolation_mode(Node::PHYSICS_INTERPOLATION_MODE_ON);

	ProjectSettings::get_singleton()->connect("settings_changed", callable_mp(this, &Viewport::_on_settings_changed));
}

Viewport::~Viewport() {
	// Erase itself from viewport textures.
	for (ViewportTexture *E : viewport_textures) {
		E->vp = nullptr;
	}
	if (world_2d.is_valid()) {
		world_2d->remove_viewport(this);
	}
	ERR_FAIL_NULL(RenderingServer::get_singleton());
	RenderingServer::get_singleton()->free_rid(viewport);
}

/////////////////////////////////

void SubViewport::set_size(const Size2i &p_size) {
	ERR_MAIN_THREAD_GUARD;
	_internal_set_size(p_size, _get_view_count());
}

void SubViewport::set_size_force(const Size2i &p_size) {
	ERR_MAIN_THREAD_GUARD;
	// Use only for setting the size from the parent SubViewportContainer with enabled stretch mode.
	// Don't expose function to scripting.
	_internal_set_size(p_size, _get_view_count(), true);
}

void SubViewport::_internal_set_size(const Size2i &p_size, const int p_view_count, bool p_force) {
	SubViewportContainer *c = Object::cast_to<SubViewportContainer>(get_parent());
	if (!p_force && c && c->is_stretch_enabled()) {
#ifdef DEBUG_ENABLED
		WARN_PRINT("Can't change the size of a `SubViewport` with a `SubViewportContainer` parent that has `stretch` enabled. Set `SubViewportContainer.stretch` to `false` to allow changing the size manually.");
#endif // DEBUG_ENABLED
		return;
	}

	_set_size(p_size, p_view_count, _get_size_2d_override(), true);

	if (c) {
		c->update_minimum_size();
		c->queue_redraw();
	}
}

Size2i SubViewport::get_size() const {
	ERR_READ_THREAD_GUARD_V(Size2());
	return _get_size();
}

void SubViewport::set_view_count(const int p_view_count) {
	ERR_MAIN_THREAD_GUARD;

	// Q: add `, _get_size_2d_override(), true` ?
	_internal_set_size(_get_size(), p_view_count);
}

int SubViewport::get_view_count() const {
	ERR_READ_THREAD_GUARD_V(1);

	return _get_view_count();
}

void SubViewport::set_size_2d_override(const Size2i &p_size) {
	ERR_MAIN_THREAD_GUARD;
	_set_size(_get_size(), _get_view_count(), p_size, true);
}

Size2i SubViewport::get_size_2d_override() const {
	ERR_READ_THREAD_GUARD_V(Size2i());
	// Rounding will cause offset issues with the
	// exact positioning of subwindows, but changing the
	// type of size_2d_override would break compatibility.
	return Size2i((_get_size_2d_override() + Size2(0.5, 0.5)).floor());
}

void SubViewport::set_size_2d_override_stretch(bool p_enable) {
	ERR_MAIN_THREAD_GUARD;
	if (p_enable == size_2d_override_stretch) {
		return;
	}

	size_2d_override_stretch = p_enable;
	_set_size(_get_size(), _get_view_count(), _get_size_2d_override(), true);
}

bool SubViewport::is_size_2d_override_stretch_enabled() const {
	ERR_READ_THREAD_GUARD_V(false);
	return size_2d_override_stretch;
}

void SubViewport::set_update_mode(UpdateMode p_mode) {
	ERR_MAIN_THREAD_GUARD;
	update_mode = p_mode;
	RS::get_singleton()->viewport_set_update_mode(get_viewport_rid(), RSE::ViewportUpdateMode(p_mode));
}

SubViewport::UpdateMode SubViewport::get_update_mode() const {
	ERR_READ_THREAD_GUARD_V(UPDATE_DISABLED);
	return update_mode;
}

void SubViewport::set_clear_mode(ClearMode p_mode) {
	ERR_MAIN_THREAD_GUARD;
	clear_mode = p_mode;
	RS::get_singleton()->viewport_set_clear_mode(get_viewport_rid(), RSE::ViewportClearMode(p_mode));
}

SubViewport::ClearMode SubViewport::get_clear_mode() const {
	ERR_READ_THREAD_GUARD_V(CLEAR_MODE_ALWAYS);
	return clear_mode;
}

DisplayServerEnums::WindowID SubViewport::get_window_id() const {
	ERR_READ_THREAD_GUARD_V(DisplayServerEnums::INVALID_WINDOW_ID);
	return DisplayServerEnums::INVALID_WINDOW_ID;
}

Transform2D SubViewport::get_screen_transform_internal(bool p_absolute_position) const {
	ERR_READ_THREAD_GUARD_V(Transform2D());
	Transform2D container_transform;
	SubViewportContainer *c = Object::cast_to<SubViewportContainer>(get_parent());
	if (c) {
		if (c->is_stretch_enabled()) {
			container_transform.scale(Vector2(c->get_stretch_shrink(), c->get_stretch_shrink()));
		}
		container_transform = c->get_viewport()->get_screen_transform_internal(p_absolute_position) * c->get_global_transform_with_canvas() * container_transform;
	} else {
		WARN_PRINT_ONCE("SubViewport is not a child of a SubViewportContainer. get_screen_transform doesn't return the actual screen position.");
	}
	return container_transform * get_final_transform();
}

Transform2D SubViewport::get_popup_base_transform() const {
	ERR_READ_THREAD_GUARD_V(Transform2D());
	if (is_embedding_subwindows()) {
		return Transform2D();
	}
	SubViewportContainer *c = Object::cast_to<SubViewportContainer>(get_parent());
	if (!c) {
		return get_final_transform();
	}
	Transform2D container_transform;
	if (c->is_stretch_enabled()) {
		container_transform.scale(Vector2(c->get_stretch_shrink(), c->get_stretch_shrink()));
	}
	return c->get_screen_transform() * container_transform * get_final_transform();
}

Viewport *SubViewport::get_section_root_viewport() const {
	if (Object::cast_to<SubViewportContainer>(get_parent()) && get_parent()->get_viewport()) {
		return get_parent()->get_viewport()->get_section_root_viewport();
	}
	SubViewport *vp = const_cast<SubViewport *>(this);
	return vp;
}

bool SubViewport::is_attached_in_viewport() const {
	return Object::cast_to<SubViewportContainer>(get_parent());
}

void SubViewport::_notification(int p_what) {
	ERR_MAIN_THREAD_GUARD;
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			RS::get_singleton()->viewport_set_active(get_viewport_rid(), true);

			SubViewportContainer *parent_svc = Object::cast_to<SubViewportContainer>(get_parent());
			if (parent_svc) {
				parent_svc->recalc_force_viewport_sizes();
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			RS::get_singleton()->viewport_set_active(get_viewport_rid(), false);
		} break;
	}
}

void SubViewport::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_size", "size"), &SubViewport::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &SubViewport::get_size);

	ClassDB::bind_method(D_METHOD("set_size_2d_override", "size"), &SubViewport::set_size_2d_override);
	ClassDB::bind_method(D_METHOD("get_size_2d_override"), &SubViewport::get_size_2d_override);

	ClassDB::bind_method(D_METHOD("set_size_2d_override_stretch", "enable"), &SubViewport::set_size_2d_override_stretch);
	ClassDB::bind_method(D_METHOD("is_size_2d_override_stretch_enabled"), &SubViewport::is_size_2d_override_stretch_enabled);

	ClassDB::bind_method(D_METHOD("set_view_count", "view_count"), &SubViewport::set_view_count);
	ClassDB::bind_method(D_METHOD("get_view_count"), &SubViewport::get_view_count);

	ClassDB::bind_method(D_METHOD("set_update_mode", "mode"), &SubViewport::set_update_mode);
	ClassDB::bind_method(D_METHOD("get_update_mode"), &SubViewport::get_update_mode);

	ClassDB::bind_method(D_METHOD("set_clear_mode", "mode"), &SubViewport::set_clear_mode);
	ClassDB::bind_method(D_METHOD("get_clear_mode"), &SubViewport::get_clear_mode);

	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "size", PROPERTY_HINT_NONE, "suffix:px"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "size_2d_override", PROPERTY_HINT_NONE, "suffix:px"), "set_size_2d_override", "get_size_2d_override");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "size_2d_override_stretch"), "set_size_2d_override_stretch", "is_size_2d_override_stretch_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "view_count"), "set_view_count", "get_view_count");
	ADD_GROUP("Render Target", "render_target_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "render_target_clear_mode", PROPERTY_HINT_ENUM, "Always,Never,Next Frame"), "set_clear_mode", "get_clear_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "render_target_update_mode", PROPERTY_HINT_ENUM, "Disabled,Once,When Visible,When Parent Visible,Always"), "set_update_mode", "get_update_mode");

	BIND_ENUM_CONSTANT(CLEAR_MODE_ALWAYS);
	BIND_ENUM_CONSTANT(CLEAR_MODE_NEVER);
	BIND_ENUM_CONSTANT(CLEAR_MODE_ONCE);

	BIND_ENUM_CONSTANT(UPDATE_DISABLED);
	BIND_ENUM_CONSTANT(UPDATE_ONCE);
	BIND_ENUM_CONSTANT(UPDATE_WHEN_VISIBLE);
	BIND_ENUM_CONSTANT(UPDATE_WHEN_PARENT_VISIBLE);
	BIND_ENUM_CONSTANT(UPDATE_ALWAYS);
}

void SubViewport::_validate_property(PropertyInfo &p_property) const {
	if (!Engine::get_singleton()->is_editor_hint()) {
		return;
	}
#ifndef XR_DISABLED
	if (is_using_xr() && (p_property.name == "size" || p_property.name == "size_2d_override" || p_property.name == "size_2d_override_stretch" || p_property.name == "view_count")) {
		p_property.usage = PROPERTY_USAGE_NONE; // Managed by XR
	} else if (p_property.name == "size") {
#else
	if (p_property.name == "size") {
#endif
		SubViewportContainer *parent_svc = Object::cast_to<SubViewportContainer>(get_parent());
		if (parent_svc && parent_svc->is_stretch_enabled()) {
			p_property.usage = PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_READ_ONLY;
		} else {
			p_property.usage = PROPERTY_USAGE_DEFAULT;
		}
	}
}

SubViewport::SubViewport() {
	RS::get_singleton()->viewport_set_size(get_viewport_rid(), get_size().width, get_size().height, get_view_count());
}

/////////////////////////////////

#if DEBUG_ENABLED
template <class T>
bool Viewport::CameraOverride<T>::is_enabled() const {
	return enabled;
}

template <class T>
void Viewport::CameraOverride<T>::enable(Viewport *p_viewport, const T *p_current_camera) {
	if (enabled) {
		return;
	}

	T *override_camera = memnew(T);
	override_camera->set_name(vformat("Override%s", T::get_class_static()));
	p_viewport->add_child(override_camera, false, Node::INTERNAL_MODE_BACK);

	override_camera->make_current();
	set_overridden_camera(p_current_camera);

	// Call to make the override camera current must happen before we enable the override to prevent the override mechanism from kicking in.
	enabled = true;
}

template <class T>
void Viewport::CameraOverride<T>::disable(T *p_current_camera) {
	if (!enabled) {
		return;
	}

	// Call to make the overridden camera current must happen after we disable the override to prevent the override mechanism from kicking in.
	enabled = false;

	T *overridden_camera = get_overridden_camera();
	if (overridden_camera) {
		overridden_camera->make_current();
	} else {
		p_current_camera->clear_current();
	}

	p_current_camera->queue_free();
	overridden_camera_id = ObjectID();
}

template <class T>
void Viewport::CameraOverride<T>::set_overridden_camera(const T *p_camera) {
	overridden_camera_id = p_camera ? p_camera->get_instance_id() : ObjectID();
}

template <class T>
T *Viewport::CameraOverride<T>::get_overridden_camera() const {
	return ObjectDB::get_instance<T>(overridden_camera_id);
}

// Explicit template instantiation to allow template definitions inside cpp file
// and prevent instantiation using other than the desired camera types.
#ifndef _2D_DISABLED
template class Viewport::CameraOverride<Camera2D>;
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
template class Viewport::CameraOverride<Camera3D>;
#endif // _3D_DISABLED
#endif // DEBUG_ENABLED
