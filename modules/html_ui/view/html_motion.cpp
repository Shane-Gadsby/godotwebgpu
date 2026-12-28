/**************************************************************************/
/*  html_motion.cpp                                                       */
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

#include "html_motion.h"

#include "core/object/class_db.h"
#include "scene/animation/particle_burst.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "servers/rendering/rendering_server.h"

#include "modules/html_ui/paint/canvas_painter.h"
#include "modules/html_ui/view/html_animation.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

#ifndef _3D_DISABLED
#include "scene/3d/camera_3d.h"
#include "scene/resources/3d/world_3d.h"
#ifndef PHYSICS_3D_DISABLED
#include "scene/3d/physics/collision_object_3d.h"
#include "servers/physics_3d/physics_server_3d.h"
#endif
#endif

namespace HtmlUI {

LocalVector<ElementMotions::Follower> ElementMotions::followers;
LocalVector<ObjectID> ElementMotions::touched;
uint64_t ElementMotions::last_id = 0;

static String _px(const Vector2 &p_value) {
	return vformat("%spx %spx", String::num(p_value.x, 3), String::num(p_value.y, 3));
}

Transform2D ElementMotions::get_view_to_window(const HtmlView *p_view) {
	const Viewport *viewport = p_view->get_viewport();
	const Window *window = p_view->get_window();
	const Transform2D xform = p_view->get_global_transform_with_canvas();
	if (window && window != viewport) {
		return window->get_popup_base_transform().affine_inverse() * viewport->get_popup_base_transform() * xform;
	}
	return xform;
}

Rect2 ElementMotions::get_visual_rect(HtmlView *p_view, NodeId p_node) {
	return p_view->get_node_transformed_rect(p_node);
}

bool ElementMotions::_locate(Object *p_object, Vector2 &r_position, Window **r_window) {
	const HtmlElement *element = Object::cast_to<HtmlElement>(p_object);
	HtmlView *view = element && element->is_valid() ? element->get_view() : nullptr;
	if (!view || !view->is_inside_tree()) {
		return false;
	}
	const Rect2 rect = get_visual_rect(view, element->get_node());
	// (Bringing the page up to date for the rectangle may have taken the element, or the view, away.)
	view = element->is_valid() ? element->get_view() : nullptr;
	if (rect == Rect2() || !view) {
		return false; // display: none
	}
	r_position = get_view_to_window(view).xform(rect.get_center());
	*r_window = view->get_window();
	return true;
}

bool ElementMotions::_locate_rect(Object *p_object, Rect2 &r_rect) {
	const HtmlElement *element = Object::cast_to<HtmlElement>(p_object);
	HtmlView *view = element && element->is_valid() ? element->get_view() : nullptr;
	if (!view || !view->is_inside_tree()) {
		return false;
	}
	const Rect2 rect = get_visual_rect(view, element->get_node());
	view = element->is_valid() ? element->get_view() : nullptr;
	if (!view) {
		return false;
	}
	r_rect = get_view_to_window(view).xform(rect);
	return rect != Rect2();
}

void ElementMotions::touch(HtmlView *p_view) {
	if (!p_view) {
		return;
	}
	const ObjectID id = p_view->get_instance_id();
	if (!touched.has(id)) {
		touched.push_back(id);
	}
}

void ElementMotions::_flush() {
	_step_followers();
	// Taken out first: updating a page runs scripts, which may call follow() and come back here.
	LocalVector<ObjectID> due;
	due = touched;
	touched.clear();
	for (const ObjectID &id : due) {
		if (HtmlView *view = ObjectDB::get_instance<HtmlView>(id)) {
			view->update_now();
		}
	}
}

bool ElementMotions::prefers_reduced_motion(const HtmlView *p_view) {
	return p_view->is_reduced_motion_active();
}

void ElementMotions::initialize() {
	CanvasItemMotion::Adapter adapter;
	adapter.locate = &ElementMotions::_locate;
	adapter.locate_rect = &ElementMotions::_locate_rect;
	adapter.flush = &ElementMotions::_flush;
	CanvasItemMotion::set_adapter(adapter);
}

void ElementMotions::finalize() {
	CanvasItemMotion::set_adapter(CanvasItemMotion::Adapter());
	followers.clear();
	touched.clear();
}

// ---------------------------------------------------------------------------------------------------------------------

namespace {

// The element itself moves, by its translate, rotate, scale and opacity properties: its place in the layout stays.
class ElementBody : public CanvasItemMotion::Body {
	Ref<HtmlElement> element;
	Vector2 middle; // in the view, where it started
	Vector2 translate;
	double opacity = 1;
	String before[4];
	static constexpr const char *PROPERTIES[4] = { "translate", "rotate", "scale", "opacity" };

	static Vector2 _read_translate(const String &p_text) {
		const Vector<String> parts = p_text.split(" ", false);
		return Vector2(parts.size() > 0 ? parts[0].to_float() : 0.0, parts.size() > 1 ? parts[1].to_float() : 0.0); // "none" is 0
	}

public:
	virtual bool is_alive() const override { return element->is_valid() && element->get_view()->is_inside_tree(); }
	virtual bool can_process() const override { return element->get_view()->can_process(); }
	virtual bool get_start(Vector2 &r_position) const override {
		r_position = ElementMotions::get_view_to_window(element->get_view()).xform(middle);
		return true;
	}
	virtual void apply(const Vector2 &p_position, real_t p_scale, real_t p_rotation, real_t p_opacity) override {
		HtmlView *view = element->get_view();
		const Vector2 at = ElementMotions::get_view_to_window(view).affine_inverse().xform(p_position);
		element->set_style("translate", _px(translate + at - middle));
		if (p_rotation != 0) {
			element->set_style("rotate", String::num(Math::rad_to_deg(p_rotation), 3) + "deg");
		}
		if (p_scale != 1) {
			element->set_style("scale", String::num(p_scale, 4));
		}
		if (p_opacity != 1) {
			element->set_style("opacity", String::num(opacity * p_opacity, 4));
		}
		ElementMotions::touch(view);
	}
	virtual void restore() override {
		for (int i = 0; i < 4; i++) {
			element->set_style(PROPERTIES[i], before[i]);
		}
		ElementMotions::touch(element->get_view()); // (nullptr when it went meanwhile)
	}
	ElementBody(const Ref<HtmlElement> &p_element) {
		element = p_element;
		HtmlView *view = element->get_view();
		middle = ElementMotions::get_visual_rect(view, element->get_node()).get_center();
		translate = _read_translate(element->get_computed_style("translate"));
		opacity = element->get_computed_style("opacity").to_float();
		for (int i = 0; i < 4; i++) {
			before[i] = element->get_style(PROPERTIES[i]);
		}
	}
};

// A picture of an element, drawn by a painter of its own: the page may change or go away meanwhile.
class ElementPicture : public CanvasItemPicture {
	CanvasPainter painter;
	DisplayList list;
	RID item;

public:
	ElementPicture(HtmlView *p_view, Control *p_control, const LayoutTree &p_tree, const DisplayList &p_list, const Rect2 &p_rect) :
			CanvasItemPicture(p_view->get_window(), p_control, ElementMotions::get_view_to_window(p_view) * Transform2D(0, p_rect.position), p_rect.size) {
		list = p_list;
		RenderingServer *rs = RenderingServer::get_singleton();
		item = rs->canvas_item_create();
		rs->canvas_item_set_parent(item, p_control->get_canvas_item());
		rs->canvas_item_set_transform(item, Transform2D(0, -p_rect.position));
		painter.replay(p_tree, list, item, true);
	}
	~ElementPicture() {
		painter.clear();
		RenderingServer::get_singleton()->free_rid(item);
	}
};

// An effect runs as an animation of the page that adds to the element's own transform.
class ElementEffectBody : public CanvasItemMotion::Body {
	Ref<HtmlElement> element;
	Ref<HtmlAnimation> animation;

public:
	virtual bool is_alive() const override { return element->is_valid(); }
	virtual bool can_process() const override { return element->get_view()->can_process(); }
	virtual bool get_start(Vector2 &r_position) const override { return false; }
	virtual void apply(const Vector2 &p_position, real_t p_scale, real_t p_rotation, real_t p_opacity) override {}
	virtual void restore() override {
		if (animation.is_valid()) {
			animation->cancel();
		}
	}
	virtual bool play_poses(const LocalVector<CanvasItemMotion::Pose> &p_poses, double p_duration, double p_delay, int p_repeat) override {
		bool moves = false, colors = false;
		for (const CanvasItemMotion::Pose &pose : p_poses) {
			moves = moves || pose.offset != Vector2() || pose.rotation != 0 || pose.scale != Vector2(1, 1);
			colors = colors || pose.modulate != Color(1, 1, 1, 1);
		}
		Array keyframes;
		for (const CanvasItemMotion::Pose &pose : p_poses) {
			Dictionary frame;
			if (moves) {
				frame["transform"] = vformat("translate(%spx, %spx) rotate(%sdeg) scale(%s, %s)", String::num(pose.offset.x, 3), String::num(pose.offset.y, 3),
						String::num(Math::rad_to_deg(pose.rotation), 3), String::num(pose.scale.x, 4), String::num(pose.scale.y, 4));
			}
			if (colors) {
				// A page has no colour to multiply by: the brightness is the strongest channel, the alpha the opacity.
				frame["filter"] = vformat("brightness(%s) opacity(%s)", String::num(MAX(pose.modulate.r, MAX(pose.modulate.g, pose.modulate.b)), 3), String::num(pose.modulate.a, 3));
			}
			keyframes.push_back(frame);
		}
		Dictionary options;
		options["duration"] = p_duration * 1000;
		options["delay"] = p_delay * 1000;
		options["iterations"] = p_repeat == 0 ? Math::INF : double(p_repeat);
		options["composite"] = "add";
		animation = element->animate(keyframes, options);
		return true;
	}
	virtual uint64_t get_key() const override { return uint64_t(element->get_view()->get_instance_id()) ^ (uint64_t(element->get_node()) << 40); }
	ElementEffectBody(const Ref<HtmlElement> &p_element) { element = p_element; }
};

} // namespace

// ---------------------------------------------------------------------------------------------------------------------

void ElementMotions::follow(const Follower &p_follower) {
	stop_following(p_follower.element.ptr());
	followers.push_back(p_follower);
	followers[followers.size() - 1].id = ++last_id;
	_flush(); // In its place from the first frame.
}

int ElementMotions::_find(uint64_t p_id) {
	for (uint32_t i = 0; i < followers.size(); i++) {
		if (followers[i].id == p_id) {
			return i;
		}
	}
	return -1;
}

void ElementMotions::element_removed(const HtmlView *p_view, NodeId p_node) {
	for (uint32_t i = 0; i < followers.size();) {
		Follower &f = followers[i];
		if (f.element->get_view() == p_view && f.element->get_node() == p_node) {
			followers.remove_at(i);
			continue;
		}
		if (f.target_element.is_valid() && f.target_element->get_view() == p_view && f.target_element->get_node() == p_node) {
			f.target_left = true; // said at the next step: not from inside the removal
		}
		i++;
	}
}

bool ElementMotions::stop_following(const HtmlElement *p_element) {
	for (uint32_t i = 0; i < followers.size(); i++) {
		if (followers[i].element->is_same(Ref<HtmlElement>(const_cast<HtmlElement *>(p_element)))) {
			followers.remove_at(i);
			return true;
		}
	}
	return false;
}

bool ElementMotions::is_following(const HtmlElement *p_element) {
	for (const Follower &f : followers) {
		if (f.element->is_same(Ref<HtmlElement>(const_cast<HtmlElement *>(p_element)))) {
			return true;
		}
	}
	return false;
}

void ElementMotions::_step_followers() {
	if (followers.is_empty()) {
		return;
	}
	struct Placed {
		uint64_t id;
		Vector2 place;
		real_t scale = 1;
		real_t angle = 0;
		int state = 0;
	};
	LocalVector<Placed> placed;
	LocalVector<Ref<HtmlElement>> ended;

	// Measure all first, then write: a page is laid out once however many follow.
	// Asking a page where something is brings it up to date, and that runs bindings, components and handlers: they may remove
	// an element that follows (or one measured before), or call follow() and stop_following(). So the list is walked by id over a
	// copy of each follower, and everything is looked up again after such a question.
	LocalVector<uint64_t> ids;
	ids.reserve(followers.size());
	for (const Follower &follower : followers) {
		ids.push_back(follower.id);
	}
	for (const uint64_t id : ids) {
		int index = _find(id);
		if (index < 0) {
			continue;
		}
		const Follower f = followers[index];
		HtmlView *view = f.element->get_view();
		Object *target = ObjectDB::get_instance(f.target);
		if (!view || !target || f.target_left) {
			if (view) {
				ended.push_back(f.element);
			}
			followers.remove_at(index);
			continue;
		}
		Placed p;
		p.id = id;
		const ::Node *node = Object::cast_to<::Node>(target);
		const CanvasItem *item = Object::cast_to<CanvasItem>(target);
		if (!view->is_inside_tree() || (node && !node->is_inside_tree()) || (item && !item->is_visible_in_tree())) {
			p.state = 2;
			placed.push_back(p);
			continue;
		}

		Vector2 at;
		bool behind = false;
		bool found = false;
#ifndef _3D_DISABLED
		if (const Node3D *node_3d = Object::cast_to<Node3D>(target)) {
			const Viewport *viewport = node_3d->get_viewport();
			const Camera3D *camera = viewport->get_camera_3d();
			if (camera && node_3d->is_visible_in_tree()) {
				found = true;
				Vector3 world = node_3d->get_global_position() + f.offset_3d;
				const Transform3D eye = camera->get_camera_transform();
				const Vector3 to = world - eye.origin;
				const real_t depth = -eye.basis.get_column(2).normalized().dot(to);
				behind = depth <= camera->get_near();
				if (behind) {
					// Where it would be pointed at: mirrored through the camera's plane, on the side it is on.
					world = eye.origin + to - eye.basis.get_column(2).normalized() * (camera->get_near() + 0.01 - depth);
				}
				at = camera->unproject_position(world);
				if (f.full_size_distance > 0) {
					p.scale = f.full_size_distance / MAX(to.length(), (real_t)0.001);
				}
#ifndef PHYSICS_3D_DISABLED
				if (f.occlusion_mask && !behind) {
					PhysicsDirectSpaceState3D *space = PhysicsServer3D::get_singleton()->space_get_direct_state(node_3d->get_world_3d()->get_space());
					if (space) {
						PS3DT::RayParameters ray;
						ray.from = eye.origin;
						ray.to = world;
						ray.collision_mask = f.occlusion_mask;
						for (const ::Node *n = node_3d; n; n = n->get_parent()) { // The thing itself is not a wall.
							if (const CollisionObject3D *body = Object::cast_to<CollisionObject3D>(n)) {
								ray.exclude.insert(body->get_rid());
							}
						}
						PS3DT::RayResult hit;
						if (space->intersect_ray(ray, hit)) {
							p.state = 2;
						}
					}
				}
#endif
				const Window *window = viewport->get_window();
				if (window && window != viewport) {
					at = window->get_popup_base_transform().affine_inverse().xform(viewport->get_popup_base_transform().xform(at));
				}
			}
		} else
#endif
		{
			found = CanvasItemMotion::get_window_position(target, view, at);
		}
		view = f.element->get_view(); // (an element as the target was asked where it is)
		if (!view) {
			continue;
		}
		if (!found || p.state == 2) {
			p.state = 2;
			placed.push_back(p);
			continue;
		}

		at = get_view_to_window(view).affine_inverse().xform(at) + f.offset;
		const Rect2 box = view->get_node_rect(f.element->get_node(), true);
		view = f.element->get_view();
		if (!view || _find(id) < 0) {
			continue; // The page, now up to date, no longer has it, or a script let go.
		}
		if (box == Rect2() && f.state != 2) {
			continue; // The page itself does not show it.
		}
		const Vector2 size = box.size * p.scale;
		Vector2 corner = at - size * f.anchor;
		const Rect2 inside = Rect2(Vector2(), view->get_size()).grow(-f.margin);
		const bool off = behind || !Rect2(Vector2(), view->get_size()).has_point(at);
		if (off && !f.keep_on_edge) {
			p.state = behind || !Rect2(Vector2(), view->get_size()).intersects(Rect2(corner, size)) ? 2 : 0;
		} else if (f.keep_on_edge && (off || !inside.encloses(Rect2(corner, size)))) {
			const Vector2 wanted = corner;
			if (behind) {
				// Push it out, so that it is at an edge and not over the middle.
				const Vector2 away = (at - view->get_size() * 0.5).normalized();
				corner += (away == Vector2() ? Vector2(0, 1) : away) * view->get_size().length();
			}
			corner = corner.clamp(inside.position, (inside.get_end() - size).max(inside.position));
			p.state = off ? 1 : 0;
			const Vector2 to = (behind ? wanted + (at - view->get_size() * 0.5).normalized() * view->get_size().length() + size * f.anchor : at) - (corner + size * 0.5);
			p.angle = Math::rad_to_deg(to.angle());
		}
		// scale works about the middle of the box.
		p.place = corner + size * 0.5 - box.size * 0.5 - box.position;
		placed.push_back(p);
	}

	for (const Placed &p : placed) {
		const int index = _find(p.id);
		if (index < 0) {
			continue;
		}
		Follower &f = followers[index];
		const Ref<HtmlElement> element = f.element;
		if (!element->is_valid()) {
			followers.remove_at(index);
			continue;
		}
		// What is to be written is worked out and remembered first: writing an attribute may run a script, after which `f` and the
		// element are not to be trusted.
		const bool state_changed = p.state != f.state;
		bool move = false, resize = false, turn = false;
		f.state = p.state;
		if (p.state != 2) {
			move = !p.place.is_equal_approx(f.place);
			resize = !Math::is_equal_approx(p.scale, f.scale);
			turn = p.state == 1 && !Math::is_equal_approx(p.angle, f.angle);
			f.place = move ? p.place : f.place;
			f.scale = resize ? p.scale : f.scale;
			f.angle = turn ? p.angle : f.angle;
		}
		if (state_changed) {
			static const char *states[] = { "shown", "edge", "hidden" };
			element->set_attribute("data-follow", states[p.state]);
			if (!element->is_valid() || _find(p.id) < 0) {
				continue;
			}
			element->set_style("visibility", p.state == 2 ? "hidden" : "");
		}
		if (move) {
			element->set_style("translate", _px(p.place));
		}
		if (resize) {
			element->set_style("scale", String::num(p.scale, 4));
		}
		if (turn) {
			element->set_style("--follow-angle", String::num(p.angle, 2) + "deg");
		}
		if (state_changed || move || resize || turn) {
			touch(element->get_view());
		}
	}
	for (const Ref<HtmlElement> &element : ended) {
		if (element->is_valid()) {
			element->set_style("visibility", "hidden");
			element->set_attribute("data-follow", "hidden");
		}
		if (HtmlView *view = element->get_view()) {
			touch(view);
			view->_fire("followend", element->get_node(), true, false);
		}
	}
}

CanvasItemMotion::Body *ElementMotions::make_picture(HtmlView *p_view, NodeId p_node) {
	DisplayList list;
	const Rect2 rect = DragDrop::capture_element(*p_view, p_node, false, list);
	Control *control = memnew(Control);
	control->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	return memnew(ElementPicture(p_view, control, p_view->layout_tree, list, rect));
}

} // namespace HtmlUI

using namespace HtmlUI;

#define MOTION_VIEW(m_ret, m_name) \
	HtmlView *view = _view(); \
	ERR_FAIL_NULL_V_MSG(view, m_ret, m_name ": the HtmlElement is no longer valid (its element was removed or its view freed)."); \
	ERR_FAIL_COND_V_MSG(!view->is_inside_tree(), m_ret, m_name " needs the HtmlView inside the scene tree.");

Ref<CanvasItemMotion> HtmlElement::translate_to(const Variant &p_target, const Dictionary &p_options) {
	MOTION_VIEW(Ref<CanvasItemMotion>(), "translate_to()");
	const bool reduced = ElementMotions::prefers_reduced_motion(view);
	const int copies = CanvasItemMotion::get_copy_count(p_options);
	LocalVector<CanvasItemMotion::Body *> bodies;
	if (copies == 0) {
		bodies.push_back(memnew(ElementBody(Ref<HtmlElement>(this))));
	}
	for (int i = 0; i < copies; i++) {
		bodies.push_back(ElementMotions::make_picture(view, node));
	}
	return CanvasItemMotion::move(view, bodies, p_target, p_options, reduced);
}

Ref<CanvasItemMotion> HtmlElement::play_effect(const StringName &p_effect, const Dictionary &p_options) {
	MOTION_VIEW(Ref<CanvasItemMotion>(), "play_effect()");
	return CanvasItemMotion::play(view, memnew(ElementEffectBody(Ref<HtmlElement>(this))), p_effect, p_options, ElementMotions::prefers_reduced_motion(view));
}

Node2D *HtmlElement::burst(const Variant &p_look, const Dictionary &p_options) {
	MOTION_VIEW(nullptr, "burst()");
	return ParticleBurst::spawn_from(this, view->get_window(), p_look, p_options, ElementMotions::prefers_reduced_motion(view));
}

void HtmlElement::follow(Object *p_target, const Dictionary &p_options) {
	HtmlView *view = _view();
	ERR_FAIL_NULL_MSG(view, "follow(): the HtmlElement is no longer valid (its element was removed or its view freed).");
	ERR_FAIL_COND_MSG(!p_target, "follow() needs a Node2D, a Node3D, a Control or an HtmlElement.");
	// A preprocessor line inside a macro's arguments does not compile under MSVC, so the 3D case is worked out first.
	bool is_3d = false;
#ifndef _3D_DISABLED
	is_3d = Object::cast_to<Node3D>(p_target) != nullptr;
#endif
	ERR_FAIL_COND_MSG(!Object::cast_to<CanvasItem>(p_target) && !Object::cast_to<HtmlElement>(p_target) && !is_3d,
			"follow() needs a Node2D, a Node3D, a Control or an HtmlElement.");
	static const Vector<String> known = { "offset", "anchor", "edge", "margin", "full_size_distance", "hidden_by" };
	for (const KeyValue<Variant, Variant> &kv : p_options) {
		if (!known.has(String(kv.key))) {
			WARN_PRINT(vformat("follow(): there is no option \"%s\". The options are: %s.", kv.key, String(", ").join(known)));
		}
	}
	ElementMotions::Follower f;
	f.element = Ref<HtmlElement>(this);
	f.target = p_target->get_instance_id();
	f.target_element = Ref<HtmlElement>(Object::cast_to<HtmlElement>(p_target));
	const Variant offset = p_options.get("offset", Vector2());
	if (offset.get_type() == Variant::VECTOR3 || offset.get_type() == Variant::VECTOR3I) {
		f.offset_3d = offset;
	} else {
		f.offset = offset;
	}
	const Variant anchor = p_options.get("anchor", "bottom");
	if (anchor.is_string()) {
		const String name = anchor;
		f.anchor = Vector2(0.5, 0.5);
		for (const String &part : name.split("-")) {
			if (part == "top") {
				f.anchor.y = 0;
			} else if (part == "bottom") {
				f.anchor.y = 1;
			} else if (part == "left") {
				f.anchor.x = 0;
			} else if (part == "right") {
				f.anchor.x = 1;
			} else {
				ERR_FAIL_COND_MSG(part != "center", vformat("follow(): \"%s\" is not an anchor. Use \"center\", \"top\", \"bottom-left\" and the like, or a Vector2 from 0 to 1.", name));
			}
		}
	} else {
		f.anchor = anchor;
	}
	const String edge = p_options.get("edge", "hide");
	ERR_FAIL_COND_MSG(edge != "hide" && edge != "stay", "follow(): \"edge\" is \"hide\" or \"stay\".");
	f.keep_on_edge = edge == "stay";
	f.margin = p_options.get("margin", 8.0);
	f.full_size_distance = p_options.get("full_size_distance", 0.0);
	f.occlusion_mask = p_options.get("hidden_by", 0);
	ElementMotions::follow(f);
}

void HtmlElement::stop_following() {
	ElementMotions::stop_following(this);
}

bool HtmlElement::is_following() const {
	return ElementMotions::is_following(this);
}
