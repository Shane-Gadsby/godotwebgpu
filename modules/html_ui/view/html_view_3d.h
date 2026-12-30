/**************************************************************************/
/*  html_view_3d.h                                                        */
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

#include "html_view.h"

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/3d/visible_on_screen_notifier_3d.h"
#include "scene/gui/color_rect.h"
#include "scene/main/viewport.h"
#include "scene/resources/drawable_texture_2d.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

#include "modules/html_ui/view/html_deprecation.h"

// A page on a surface in the 3D world: a flat panel, a curved screen, or any mesh with UVs. HtmlView3D owns a SubViewport with
// an HtmlView in it and a mesh that shows the viewport's texture, and turns a ray (a mouse through a Camera3D, an XR controller,
// anything that has an origin and a direction) into the same mouse events the page would get on a 2D screen, through the
// surface's UV. See modules/html_ui/DESIGN.md "World-space UI and HDR brightness".
class HtmlView3D : public Node3D {
	GDCLASS(HtmlView3D, Node3D);

public:
	enum Shape {
		SHAPE_QUAD,
		SHAPE_CURVED,
		SHAPE_CUSTOM,
	};

	enum RedrawMode {
		REDRAW_ON_CHANGE, // the viewport draws once after the page painted (or a slotted Control drew), never otherwise
		REDRAW_ALWAYS, // every frame, as a SubViewport does by default
		REDRAW_MANUAL, // only request_redraw()
	};

	enum Shading {
		SHADING_EMISSIVE, // the page is the surface's own light, like a screen: scene lights do not change it, paper white and brightness scale it
		SHADING_LIT, // the page is the surface's albedo, like a printed sign: scene lights shade it
	};

	enum Anisotropy {
		ANISOTROPY_DEFAULT, // whatever the viewport's level is (project setting rendering/textures/default_filters/anisotropic_filtering_level)
		ANISOTROPY_2X,
		ANISOTROPY_4X,
		ANISOTROPY_8X,
		ANISOTROPY_16X,
	};

	// What a ray found on the surface, in the node's local space until it is turned into a Dictionary.
	struct Hit {
		bool hit = false;
		float t = 0.0f; // the ray parameter: origin + direction * t, the same in local and world space
		Vector3 local_point;
		Vector3 local_normal;
		Vector2 uv;
		int tri = -1; // SHAPE_CUSTOM: the triangle that was hit (or whose plane an extended ray used)
	};

private:
	// The inner nodes (internal children, not saved with the scene).
	SubViewport *viewport = nullptr;
	HtmlView *view = nullptr;
	ColorRect *backdrop = nullptr;
	MeshInstance3D *mesh_instance = nullptr;
	VisibleOnScreenNotifier3D *notifier = nullptr;
	bool on_screen = true; // until a renderer says otherwise
	bool redraw_when_offscreen = false;
	Ref<ArrayMesh> built_mesh;
	Ref<ShaderMaterial> builtin_material;
	Ref<DrawableTexture2D> drawable;
	bool drawable_ready = false;

	// ---- Properties ----
	Ref<HtmlDocument> document;
	Vector<Ref<CssStyleSheet>> stylesheets;
	Vector2 size = Vector2(1.6f, 0.9f);
	Vector2i resolution = Vector2i(1024, 576);
	Shape shape = SHAPE_QUAD;
	float curve_angle = 60.0f; // degrees of arc the page's width covers; positive bends the edges towards the viewer
	int curve_segments = 32;
	Ref<Mesh> custom_mesh;
	bool double_sided = false;
	bool transparent = true;
	Color background_color = Color(1, 1, 1, 1);
	Shading shading = SHADING_EMISSIVE;
	float brightness = 1.0f;
	float paper_white = 0.0f;
	Ref<Material> custom_material;
	StringName texture_parameter = "page";
	bool mipmaps = true;
	Anisotropy anisotropy = ANISOTROPY_DEFAULT;
	float lod_bias = 0.0f;
	RedrawMode redraw_mode = REDRAW_ON_CHANGE;
	float max_redraw_rate = 0.0f;
	bool mouse_input = true;
	NodePath camera_path;
	uint32_t occlusion_mask = 0;
	float max_pointer_distance = 0.0f;
	bool consume_input = true;
	bool focus_on_click = true;
	bool gamepad_input = true;

	// ---- Redraw ----
	bool dirty = true;
	bool blit_pending = false;
	bool blit_requested = false;
	uint64_t redraw_count = 0;
	uint64_t blit_count = 0;
	static inline uint64_t ray_tests = 0;
	// The last ray tested against this panel and what it gave, for the inputs the answer is made from: the ray, the panel's transform, its
	// shape and the mesh it picks on. Every panel hears each mouse event and asks every other panel whether it is nearer, so without this a
	// panel is tested once by itself and once by each panel that it overlaps, for one event; and a laser pointer that has not moved tests
	// the same ray again each frame.
	struct RayCache {
		bool valid = false;
		Vector3 origin, direction;
		Transform3D xform;
		Vector2 size;
		int shape = 0;
		float curve_angle = 0.0f;
		bool double_sided = false;
		uint32_t mesh_serial = 0;
		Hit hit;
	};
	mutable RayCache ray_cache;
	uint32_t mesh_serial = 0; // grows whenever the triangles picked on are made again
	Hit _cached_local_hit(const Vector3 &p_origin, const Vector3 &p_direction) const;
	double since_redraw = 1e9;
	void _mark_dirty();
	bool _try_redraw();
	void _on_view_painted();
	void _on_screen_entered();
	void _on_screen_exited();
	void _update_always_mode();
	void _update_page_processing();
	void _on_watched_changed();
	void _watch(Node *p_node);
	void _on_watched_child_entered(Node *p_child);
	void _request_blit();
	void _do_blit();
	static void _frame_drawn(uint64_t p_id);
	bool _mipmaps_available() const;
	void _rebuild_drawable();
	void _apply_texture();

	// ---- Surface ----
	struct Tri {
		Vector3 a, b, c;
		Vector2 ua, ub, uc;
		Vector3 normal; // from the mesh's normals when it has them, else its winding; 0 when neither says
	};
	LocalVector<Tri> tris; // SHAPE_CUSTOM's picking surface
	void _rebuild_mesh();
	void _rebuild_picking();
	void _rebuild_material();
	void _sync_view();
	void _sync_size();
	float _curve_radians() const;
	// p_extended carries on past the surface's edge (a held pointer); for SHAPE_CUSTOM that is the plane of triangle p_tri_hint, the
	// last one the pointer was over, with the triangle's UV mapping continued linearly.
	Hit _raycast_local(const Vector3 &p_origin, const Vector3 &p_direction, bool p_extended, int p_tri_hint = -1) const;
	bool _uv_to_local(const Vector2 &p_uv, Vector3 &r_point, Vector3 *r_normal = nullptr) const;
	Dictionary _hit_to_dictionary(const Hit &p_hit, const Vector3 &p_world_direction) const;

	// ---- Pointers ----
	struct Pointer {
		bool inside = false; // the last ray was on the surface (or the pointer holds a button and is dragging off it)
		bool on_surface = false; // the last ray was on the surface itself
		bool has_pos = false;
		Vector2 pos; // page pixels, as last sent
		int last_tri = -1; // SHAPE_CUSTOM: the triangle the pointer was last over
		uint32_t buttons = 0; // MouseButtonMask bits held
		uint64_t last_press_msec = 0; // on HtmlView::interaction_msec()
		Vector2 last_press_pos;
		MouseButton last_press_button = MouseButton::NONE;
	};
	HashMap<int, Pointer> pointers;
	int owner = -1;
	bool mouse_in_viewport = false;
	bool focused = false;
	void _enter_viewport();
	void _leave_viewport();
	void _deliver_motion(int p_id, Pointer &p_pointer, const Vector2 &p_pos, const Ref<InputEventWithModifiers> &p_modifiers);
	void _deliver_button(int p_id, Pointer &p_pointer, MouseButton p_button, bool p_pressed, bool p_double, const Ref<InputEventWithModifiers> &p_modifiers);
	bool _pointer_blocked(int p_id) const;
	bool _held_elsewhere(int p_id) const; // another panel's pointer p_id holds a button
	bool _pointer_move(int p_id, const Vector3 &p_origin, const Vector3 &p_direction, const Ref<InputEventWithModifiers> &p_modifiers);
	bool _pointer_button(int p_id, MouseButton p_button, bool p_pressed, bool p_double_from_event, const Ref<InputEventWithModifiers> &p_modifiers);
	bool _is_nearest(const Vector3 &p_origin, const Vector3 &p_direction, float p_t) const;
	bool _occluded(const Vector3 &p_origin, const Vector3 &p_direction, float p_t) const;
	Camera3D *_get_camera() const;
	void _mouse_event(const Ref<InputEvent> &p_event);
	Hit _pointer_hit(int p_id, const Vector3 &p_origin, const Vector3 &p_direction, bool p_drag) const;

	// ---- Drags that leave the panel (view/html_view_3d_drag.cpp, task 252) ----
	// While a pointer of this panel carries an HTML drag and its ray is off the panel's surface, the drag is routed: to another
	// panel's page (as a foreign drag target, by ray), or to a Control of this panel's own viewport (can_drop_data and drop_data, by
	// the ray's screen position), with a ghost on a quad that follows the ray.
	struct DragRoute {
		Vector3 origin, direction; // the last ray
		float distance = 1.0f; // along the ray, where it meets this panel's own plane or cylinder: the ghost rides there over nothing
		ObjectID target_panel; // the panel whose page has taken the drag as a foreign one
		Vector2 target_page; // and where, in its page pixels
		ObjectID target_control; // the Control that said yes to can_drop_data
		Point2 control_local; // and where, in its own space
		Point2 screen; // the ray's position on the viewport's screen
		ObjectID anchor; // the Control that owns the viewport's own Godot drag, so its Controls see DRAG_BEGIN and DRAG_END
		bool viewport_drag = false;
		HtmlUI::GhostCopy *ghost = nullptr;
		ObjectID ghost_root; // top level Node3D with the SubViewport and the quad
		ObjectID ghost_quad;
		bool ghost_tried = false;
	};
	HashMap<int, DragRoute> drag_routes;
	void _drag_update(int p_id, const Vector3 &p_origin, const Vector3 &p_direction);
	void _drag_release(int p_id);
	void _drag_abort(int p_id, bool p_deferred = false);
	void _drag_tick();
	void _drag_leave_targets(DragRoute &p_route);
	void _drag_free_route(DragRoute &p_route, bool p_deferred = false);
	void _drag_make_ghost(DragRoute &p_route);
	void _drag_place_ghost(DragRoute &p_route, const Hit *p_hit, const HtmlView3D *p_over);
	void _drag_start_viewport_drag(DragRoute &p_route, const Variant &p_data);
	void _drag_end_viewport_drag(DragRoute &p_route, bool p_deferred = false);
	Control *_drag_find_control(DragRoute &p_route, const Variant &p_data, Point2 &r_local);

	// ---- HDR ----
	struct HdrTest {
		bool active = false;
		bool enabled = false;
		float reference_nits = 0.0f;
	} hdr_test;
	float hdr_multiplier = 1.0f;
	double hdr_poll_time = 1e9;
	void _hdr_poll(double p_delta);
	void _apply_brightness();

	static LocalVector<HtmlView3D *> instances;
	static HashMap<int, Ref<Shader>> shared_shaders;
	static inline Ref<ShaderMaterial> blit_material; // the replacing copy of the viewport into the mipmapped texture (task 770)
	static String _shader_code(bool p_double_sided, bool p_transparent);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;

public:
	virtual void input(const Ref<InputEvent> &p_event) override;

	HtmlView *get_view() const { return view; }
	SubViewport *get_sub_viewport() const { return viewport; }
	MeshInstance3D *get_mesh_instance() const { return mesh_instance; }
	// The texture the surface shows: the mipmapped copy once there is one, else the viewport's own.
	Ref<Texture2D> get_texture() const;

	void set_document(const Ref<HtmlDocument> &p_document);
	Ref<HtmlDocument> get_document() const { return document; }
	void set_stylesheets(const TypedArray<CssStyleSheet> &p_sheets);
	TypedArray<CssStyleSheet> get_stylesheets() const;
	void load_html_string(const String &p_html, const String &p_base_path = "");

	void set_size(const Vector2 &p_size);
	Vector2 get_size() const { return size; }
	void set_resolution(const Vector2i &p_resolution);
	Vector2i get_resolution() const { return resolution; }
	void set_shape(Shape p_shape);
	Shape get_shape() const { return shape; }
	void set_curve_angle(float p_degrees);
	float get_curve_angle() const { return curve_angle; }
	void set_curve_segments(int p_segments);
	int get_curve_segments() const { return curve_segments; }
	void set_custom_mesh(const Ref<Mesh> &p_mesh);
	Ref<Mesh> get_custom_mesh() const { return custom_mesh; }
	void set_double_sided(bool p_enabled);
	bool is_double_sided() const { return double_sided; }
	void set_transparent(bool p_enabled);
	bool is_transparent() const { return transparent; }
	void set_background_color(const Color &p_color);
	Color get_background_color() const { return background_color; }
	void set_shading(Shading p_shading);
	Shading get_shading() const { return shading; }
	void set_brightness(float p_brightness);
	float get_brightness() const { return brightness; }
	void set_paper_white(float p_nits);
	float get_paper_white() const { return paper_white; }
	float get_hdr_multiplier() const { return hdr_multiplier; }
	void set_hdr_test_environment(bool p_active, bool p_enabled = false, float p_reference_nits = 0.0f);
	void set_custom_material(const Ref<Material> &p_material);
	Ref<Material> get_custom_material() const { return custom_material; }
	void set_texture_parameter(const StringName &p_name);
	StringName get_texture_parameter() const { return texture_parameter; }
	void set_mipmaps(bool p_enabled);
	bool has_mipmaps() const { return mipmaps; }
	void set_anisotropy(Anisotropy p_level);
	Anisotropy get_anisotropy() const { return anisotropy; }
	void set_lod_bias(float p_bias);
	float get_lod_bias() const { return lod_bias; }

	void set_redraw_mode(RedrawMode p_mode);
	RedrawMode get_redraw_mode() const { return redraw_mode; }
	void set_max_redraw_rate(float p_rate);
	float get_max_redraw_rate() const { return max_redraw_rate; }
	void request_redraw();
	// A panel no camera sees keeps its last picture and draws nothing until it comes into view (the page itself carries on).
	void set_redraw_when_offscreen(bool p_enabled);
	bool get_redraw_when_offscreen() const { return redraw_when_offscreen; }
	bool is_on_screen() const { return on_screen; }
	void set_on_screen_for_test(bool p_on_screen); // what the renderer's visibility notifier would say
	uint64_t get_redraw_count() const { return redraw_count; }
	uint64_t get_blit_count() const { return blit_count; }
	// How many rays have been tested against a panel's surface, all panels together (tests: the cost of one mouse event).
	static uint64_t get_ray_tests_for_test() { return ray_tests; }
	// Tests and tools: finish the copy into the mipmapped texture as the end of the frame would.
	void complete_redraw_for_test();

	void set_mouse_input(bool p_enabled);
	bool has_mouse_input() const { return mouse_input; }
	void set_camera_path(const NodePath &p_path) { camera_path = p_path; }
	NodePath get_camera_path() const { return camera_path; }
	void set_occlusion_mask(uint32_t p_mask) { occlusion_mask = p_mask; }
	uint32_t get_occlusion_mask() const { return occlusion_mask; }
	void set_max_pointer_distance(float p_distance) { max_pointer_distance = MAX(0.0f, p_distance); }
	float get_max_pointer_distance() const { return max_pointer_distance; }
	void set_consume_input(bool p_enabled) { consume_input = p_enabled; }
	bool get_consume_input() const { return consume_input; }
	void set_focus_on_click(bool p_enabled) { focus_on_click = p_enabled; }
	bool get_focus_on_click() const { return focus_on_click; }
	void set_gamepad_input(bool p_enabled) { gamepad_input = p_enabled; }
	bool has_gamepad_input() const { return gamepad_input; }

	// The first hit of a ray (world space) on the surface: {hit, point, normal, uv, page_position, distance}, empty when it misses.
	// max_distance 0 is unlimited. The surface is one sided unless double_sided: a ray from behind misses.
	Dictionary raycast(const Vector3 &p_origin, const Vector3 &p_direction, float p_max_distance = 0.0f) const;
	Hit raycast_hit(const Vector3 &p_origin, const Vector3 &p_direction, float p_max_distance = 0.0f) const;
	// Page pixels (the HtmlView's coordinates) to a point on the surface in world space, and back for a world point on it.
	Vector3 page_to_world(const Vector2 &p_page) const;
	Vector2 world_to_page(const Vector3 &p_world) const;

	// Pointers. id 0 is the mouse, XR controllers and other lasers use their own. A pointer with a button down keeps the
	// page until it lets go; of several pointers over the page the one that moved last drives hover. Positions are rays in world
	// space. Return whether the pointer is on the page.
	bool pointer_move(int p_id, const Vector3 &p_origin, const Vector3 &p_direction);
	bool pointer_button(int p_id, MouseButton p_button, bool p_pressed);
	// Wheel in notches, DOM convention: positive y scrolls the page down, positive x to the right.
	bool pointer_scroll(int p_id, const Vector2 &p_notches);
	void pointer_exit(int p_id);
	bool is_pointer_inside(int p_id) const;
	Vector2 get_pointer_position(int p_id) const;
	int get_pointer_owner() const { return owner; }

	// The state of a drag this panel's pointer carries off its surface: {active, target_panel (an HtmlView3D or null), target_control
	// (a Control or null), ghost (the Node3D carrying the ghost quad or null), ghost_quad (the MeshInstance3D or null)}; empty when none.
	Dictionary get_drag_route(int p_id) const;
	void tick_drag_for_test() { _drag_tick(); } // the frame's work for routed drags (the node does it in its own process)

	// Keyboard, gamepad and action input goes to the page while it has focus (a press on it focuses it when focus_on_click is on;
	// one panel at a time has focus).
	void grab_focus();
	void release_focus();
	bool has_focus() const { return focused; }

	static const LocalVector<HtmlView3D *> &get_instances() { return instances; }
	static void free_shared_shaders();
	// The name and code of the four spatial shaders the quad can use (cull_back or cull_disabled, opaque or premultiplied blend), for the
	// export baker (task 203). The key of the name is the one of shared_shaders: bit 0 double sided, bit 1 transparent; then the blit and the
	// quad of a dragged item (get_drag_shader_codes(), task 1207).
	static void get_shader_codes(Vector<Pair<String, String>> &r_codes);
	static void get_drag_shader_codes(Vector<Pair<String, String>> &r_codes);

	HtmlView3D();
	~HtmlView3D();

public:
	// Deprecated names (html_deprecation.h).
	bool _deprecated_has_mipmaps() const {
		HtmlUI::warn_deprecated("HtmlView3D.has_mipmaps()", "is_mipmaps()");
		return has_mipmaps();
	}
	bool _deprecated_has_mouse_input() const {
		HtmlUI::warn_deprecated("HtmlView3D.has_mouse_input()", "is_mouse_input()");
		return has_mouse_input();
	}
	bool _deprecated_has_gamepad_input() const {
		HtmlUI::warn_deprecated("HtmlView3D.has_gamepad_input()", "is_gamepad_input()");
		return has_gamepad_input();
	}
};

VARIANT_ENUM_CAST(HtmlView3D::Shape);
VARIANT_ENUM_CAST(HtmlView3D::RedrawMode);
VARIANT_ENUM_CAST(HtmlView3D::Shading);
VARIANT_ENUM_CAST(HtmlView3D::Anisotropy);
