/**************************************************************************/
/*  canvas_item_motion.cpp                                                */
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

#include "canvas_item_motion.h"

#include "core/config/engine.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/2d/node_2d.h"
#include "scene/animation/tween.h"
#include "scene/gui/control.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/curve.h"
#include "servers/display/display_server.h"

#ifndef _3D_DISABLED
#include "scene/3d/camera_3d.h"
#endif

CanvasItemMotion::Adapter CanvasItemMotion::adapter;
LocalVector<Ref<CanvasItemMotion>> CanvasItemMotion::active;
HashMap<StringName, Callable> CanvasItemMotion::effects;

static const char *BUILTIN_EFFECTS[] = { "bounce", "pop", "shake", "pulse", "flash" };

// A position on a viewport's canvas-independent screen, in the pixels of the window that shows the viewport.
static Vector2 _viewport_to_window(const Viewport *p_viewport, const Vector2 &p_position) {
	const Window *window = p_viewport->get_window();
	if (!window || window == p_viewport) {
		return p_position;
	}
	return window->get_popup_base_transform().affine_inverse().xform(p_viewport->get_popup_base_transform().xform(p_position));
}

bool CanvasItemMotion::get_window_position(const Variant &p_target, CanvasItem *p_owner, Vector2 &r_position) {
	if (p_target.get_type() == Variant::VECTOR2 || p_target.get_type() == Variant::VECTOR2I) {
		if (!p_owner || !p_owner->is_inside_tree()) {
			return false;
		}
		r_position = _viewport_to_window(p_owner->get_viewport(), p_owner->get_canvas_transform().xform(Vector2(p_target)));
		return true;
	}
	Object *object = p_target.get_validated_object();
	if (!object) {
		return false;
	}
	if (CanvasItem *item = Object::cast_to<CanvasItem>(object)) {
		if (!item->is_inside_tree()) {
			return false;
		}
		const Control *control = Object::cast_to<Control>(item);
		const Vector2 middle = control ? control->get_size() * 0.5 : Vector2();
		r_position = _viewport_to_window(item->get_viewport(), item->get_global_transform_with_canvas().xform(middle));
		return true;
	}
#ifndef _3D_DISABLED
	if (Node3D *node = Object::cast_to<Node3D>(object)) {
		if (!node->is_inside_tree()) {
			return false;
		}
		const Camera3D *camera = node->get_viewport()->get_camera_3d();
		const Vector3 at = node->get_global_position();
		if (!camera || camera->is_position_behind(at)) {
			return false;
		}
		r_position = _viewport_to_window(node->get_viewport(), camera->unproject_position(at));
		return true;
	}
#endif
	Window *window = nullptr;
	return adapter.locate && adapter.locate(object, r_position, &window);
}

bool CanvasItemMotion::get_window_rect(Object *p_object, Rect2 &r_rect) {
	CanvasItem *item = Object::cast_to<CanvasItem>(p_object);
	if (item && item->is_inside_tree()) {
		Rect2 own(-8, -8, 16, 16);
		if (const Control *control = Object::cast_to<Control>(item)) {
			own = Rect2(Vector2(), control->get_size());
		} else if (item->has_method(SNAME("get_rect"))) { // Sprite2D, TouchScreenButton
			own = item->call(SNAME("get_rect"));
		} else if (const Node2D *node = Object::cast_to<Node2D>(item)) {
			const Rect2 content = node->get_layout_extent(); // what it and its children draw
			own = content.has_area() ? content : own;
		}
		Transform2D xform = item->get_global_transform_with_canvas();
		const Viewport *viewport = item->get_viewport();
		const Window *window = item->get_window();
		if (window && window != viewport) {
			xform = window->get_popup_base_transform().affine_inverse() * viewport->get_popup_base_transform() * xform;
		}
		r_rect = xform.xform(own);
		return true;
	}
	if (adapter.locate_rect && adapter.locate_rect(p_object, r_rect)) {
		return true;
	}
	Vector2 middle;
	if (item || !p_object || !get_window_position(p_object, nullptr, middle)) {
		return false;
	}
	r_rect = Rect2(middle - Vector2(8, 8), Vector2(16, 16));
	return true;
}

bool CanvasItemMotion::reduced_motion() {
	const DisplayServer *ds = DisplayServer::get_singleton();
	return ds && ds->accessibility_should_reduce_animation() > 0;
}

// ---------------------------------------------------------------------------------------------------------------------

bool CanvasItemMotion::parse_time(const Variant &p_value, double &r_seconds) {
	if (p_value.is_num()) {
		r_seconds = p_value;
	} else if (p_value.is_string()) {
		const String text = String(p_value).strip_edges().to_lower();
		if (text.ends_with("ms") && text.trim_suffix("ms").is_valid_float()) {
			r_seconds = text.trim_suffix("ms").to_float() / 1000.0;
		} else if (text.ends_with("s") && text.trim_suffix("s").is_valid_float()) {
			r_seconds = text.trim_suffix("s").to_float();
		} else {
			return false;
		}
	} else {
		return false;
	}
	r_seconds = MAX(r_seconds, 0.0);
	return Math::is_finite(r_seconds);
}

bool CanvasItemMotion::read_time(const Variant &p_value, const char *p_call, const char *p_name, double &r_seconds) {
	if (!p_value.is_num()) {
		return p_value.is_string() && parse_time(p_value, r_seconds);
	}
	const double msec = p_value;
	if (!Math::is_finite(msec)) {
		return false;
	}
	if (msec > 0.0 && msec < 10.0) {
		WARN_PRINT(vformat("%s: %s is %s ms. Times are in milliseconds, not seconds.", p_call, p_name, String::num(msec)));
	}
	r_seconds = MAX(msec, 0.0) / 1000.0;
	return true;
}

bool CanvasItemMotion::read_time_option(const Dictionary &p_options, const char *p_key, const char *p_call, double &r_seconds) {
	return !p_options.has(p_key) || read_time(p_options[p_key], p_call, p_key, r_seconds);
}

bool CanvasItemMotion::Easing::parse(const Variant &p_value) {
	if (p_value.get_type() == Variant::CALLABLE) {
		callable = p_value;
		return callable.is_valid();
	}
	if (p_value.get_type() == Variant::OBJECT) {
		curve = p_value;
		return curve.is_valid();
	}
	if (!p_value.is_string()) {
		return false;
	}
	const String text = String(p_value).strip_edges().to_lower();
	if (text == "ease") {
		bezier = Vector4(0.25, 0.1, 0.25, 1);
	} else if (text == "ease-in") {
		bezier = Vector4(0.42, 0, 1, 1);
	} else if (text == "ease-out") {
		bezier = Vector4(0, 0, 0.58, 1);
	} else if (text == "ease-in-out") {
		bezier = Vector4(0.42, 0, 0.58, 1);
	} else if (text.begins_with("cubic-bezier(") && text.ends_with(")")) {
		const Vector<String> parts = text.trim_prefix("cubic-bezier(").trim_suffix(")").split(",");
		if (parts.size() != 4) {
			return false;
		}
		for (int i = 0; i < 4; i++) {
			if (!parts[i].strip_edges().is_valid_float()) {
				return false;
			}
			bezier[i] = parts[i].to_float();
		}
		if (bezier.x < 0 || bezier.x > 1 || bezier.z < 0 || bezier.z > 1) {
			return false;
		}
	} else if (text != "linear") {
		// "ease-out-back" and so on: a Tween's easing and transition.
		static const char *eases[] = { "ease-in-out-", "ease-out-in-", "ease-in-", "ease-out-" };
		static const char *transitions[] = { "linear", "sine", "quint", "quart", "quad", "expo", "elastic", "cubic", "circ", "bounce", "back", "spring" };
		String rest;
		for (const char *e : eases) {
			if (text.begins_with(e)) {
				rest = text.trim_prefix(e);
				break;
			}
		}
		bool known = false;
		for (const char *t : transitions) {
			known = known || rest == t;
		}
		if (!known) {
			return false;
		}
	}
	name = text;
	return true;
}

static real_t _bezier(const Vector4 &p_b, real_t p_x) {
	real_t low = 0, high = 1, t = p_x;
	for (int i = 0; i < 24; i++) {
		const real_t x = 3 * (1 - t) * (1 - t) * t * p_b.x + 3 * (1 - t) * t * t * p_b.z + t * t * t;
		if (Math::abs(x - p_x) < 0.00001) {
			break;
		}
		(x < p_x ? low : high) = t;
		t = (low + high) * 0.5;
	}
	return 3 * (1 - t) * (1 - t) * t * p_b.y + 3 * (1 - t) * t * t * p_b.w + t * t * t;
}

real_t CanvasItemMotion::Easing::sample(real_t p_t) const {
	if (p_t <= 0 || p_t >= 1) {
		return CLAMP(p_t, (real_t)0, (real_t)1);
	}
	if (callable.is_valid()) {
		return callable.call(p_t);
	}
	if (curve.is_valid()) {
		return curve->sample_baked(p_t);
	}
	const String text = name;
	if (text == "linear") {
		return p_t;
	}
	if (text.is_empty() || text.begins_with("cubic-bezier") || text == "ease" || text == "ease-in" || text == "ease-out" || text == "ease-in-out") {
		return _bezier(bezier, p_t);
	}
	static const char *transitions[] = { "linear", "sine", "quint", "quart", "quad", "expo", "elastic", "cubic", "circ", "bounce", "back", "spring" };
	Tween::EaseType ease = Tween::EASE_OUT;
	String rest = text.trim_prefix("ease-");
	if (rest.begins_with("in-out-")) {
		ease = Tween::EASE_IN_OUT;
	} else if (rest.begins_with("out-in-")) {
		ease = Tween::EASE_OUT_IN;
	} else if (rest.begins_with("in-")) {
		ease = Tween::EASE_IN;
	}
	for (int i = 0; i < (int)std_size(transitions); i++) {
		if (rest.ends_with(transitions[i])) {
			return Tween::run_equation(Tween::TransitionType(i), ease, p_t, 0, 1, 1);
		}
	}
	return p_t;
}

int CanvasItemMotion::get_copy_count(const Dictionary &p_options) {
	const int count = p_options.get("count", 1);
	if (count > 1) {
		return MIN(count, MAX_COPIES); // Several can only be copies.
	}
	return bool(p_options.get("clone", false)) ? 1 : 0;
}

#define OPTION_FAIL(m_text) \
	{ \
		for (Body *b : p_bodies) { \
			memdelete(b); \
		} \
		ERR_FAIL_V_MSG(Ref<CanvasItemMotion>(), m_text); \
	}

static String _unknown_option(const Dictionary &p_options, const Vector<String> &p_known) {
	for (const KeyValue<Variant, Variant> &kv : p_options) {
		if (!p_known.has(String(kv.key))) {
			return kv.key;
		}
	}
	return String();
}

Ref<CanvasItemMotion> CanvasItemMotion::move(CanvasItem *p_owner, const LocalVector<Body *> &p_bodies, const Variant &p_target, const Dictionary &p_options, bool p_reduced) {
	static const Vector<String> known = { "duration", "delay", "easing", "arc", "scale", "rotation", "opacity", "clone", "count", "stagger", "spread", "from", "on_land" };
	const String unknown = _unknown_option(p_options, known);
	if (!unknown.is_empty()) {
		WARN_PRINT(vformat("translate_to(): there is no option \"%s\". The options are: %s.", unknown, String(", ").join(known)));
	}
	Ref<CanvasItemMotion> motion;
	motion.instantiate();
	CanvasItemMotion &m = **motion;
	if (!read_time_option(p_options, "duration", "translate_to()", m.duration) || !read_time_option(p_options, "delay", "translate_to()", m.delay) || !read_time_option(p_options, "stagger", "translate_to()", m.stagger)) {
		OPTION_FAIL("translate_to(): duration, delay and stagger take milliseconds (500) or a string (\"500ms\").");
	}
	if (p_options.has("easing") && !m.easing.parse(p_options["easing"])) {
		OPTION_FAIL(vformat("translate_to(): \"%s\" is not an easing. Use a CSS easing (\"ease-in\", \"cubic-bezier(...)\"), \"ease-out-back\" and the like, a Curve or a Callable.", p_options["easing"]));
	}
	m.owner_id = p_owner->get_instance_id();
	m.arc = p_options.get("arc", 0.0);
	m.end_scale = p_options.get("scale", 1.0);
	m.end_rotation = p_options.get("rotation", 0.0);
	m.end_opacity = p_options.get("opacity", 1.0);
	m.on_land = p_options.get("on_land", Callable());
	if (p_target.get_type() == Variant::OBJECT) {
		Object *object = p_target.get_validated_object();
		if (!object) {
			OPTION_FAIL("translate_to(): the target does not exist.");
		}
		m.target_is_object = true;
		m.target_id = object->get_instance_id();
		m.target_kept = Ref<RefCounted>(Object::cast_to<RefCounted>(object));
	} else if (p_target.get_type() == Variant::VECTOR2 || p_target.get_type() == Variant::VECTOR2I) {
		m.target_canvas_position = p_target;
	} else {
		OPTION_FAIL("translate_to(): the target must be an HtmlElement, a CanvasItem, a Node3D or a Vector2.");
	}
	if (!get_window_position(p_target, p_owner, m.last_target)) {
		OPTION_FAIL("translate_to(): the target is not on the screen's tree (a node outside the scene tree, an element without a box, or a 3D node behind the camera).");
	}
	Vector2 from;
	if (p_options.has("from")) {
		if (!get_window_position(p_options["from"], p_owner, from)) {
			OPTION_FAIL("translate_to(): \"from\" must be a position or something that is on the screen.");
		}
		m.from_set = true;
	}
	const real_t spread = p_options.get("spread", 0.0);
	for (uint32_t i = 0; i < p_bodies.size(); i++) {
		Item item;
		item.body = p_bodies[i];
		item.delay = m.delay + m.stagger * i;
		if (m.from_set) {
			item.start = from;
		} else {
			item.body->get_start(item.start);
		}
		// The way that bends up, whichever way it goes; straight up or down, to the right.
		const Vector2 way = m.last_target - item.start;
		item.side = way.x < 0 ? -1 : 1;
		if (spread > 0) {
			item.bulge = Vector2(spread * Math::sqrt(Math::randf()), 0).rotated(Math::randf() * Math::TAU);
		}
		m.items.push_back(item);
		if (item.delay > 0 && m.items.size() >= 1 && get_copy_count(p_options) > 0) {
			item.body->set_shown(false);
		}
	}
	m.instant = p_reduced;
	m.running = true;
	active.push_back(motion);
	if (!m.instant) {
		m._advance(0); // Already in its place when the next frame is drawn.
		if (adapter.flush) {
			adapter.flush();
		}
	} else {
		for (Item &item : m.items) {
			item.body->set_shown(false);
		}
	}
	return motion;
}

#undef OPTION_FAIL

Ref<CanvasItemMotion> CanvasItemMotion::play(CanvasItem *p_owner, Body *p_body, const StringName &p_effect, const Dictionary &p_options, bool p_reduced) {
	static const Vector<String> known = { "duration", "delay", "strength", "direction", "repeat" };
	const String unknown = _unknown_option(p_options, known);
	if (!unknown.is_empty()) {
		WARN_PRINT(vformat("play_effect(): there is no option \"%s\". The options are: %s.", unknown, String(", ").join(known)));
	}
	Ref<CanvasItemMotion> motion;
	motion.instantiate();
	CanvasItemMotion &m = **motion;
	Item item;
	item.body = p_body;
	m.items.push_back(item); // Freed with the motion from here on.
	const PackedStringArray names = get_effect_names();
	ERR_FAIL_COND_V_MSG(!names.has(p_effect), Ref<CanvasItemMotion>(), vformat("play_effect(): there is no effect \"%s\". The effects are: %s. CanvasItemMotion.register_effect() adds one.", p_effect, String(", ").join(names)));
	m.is_effect = true;
	m.effect = p_effect;
	m.owner_id = p_owner->get_instance_id();
	m.duration = p_effect == SNAME("pop") || p_effect == SNAME("flash") ? 0.3 : (p_effect == SNAME("pulse") ? 0.6 : 0.4);
	ERR_FAIL_COND_V_MSG(!read_time_option(p_options, "duration", "play_effect()", m.duration) || !read_time_option(p_options, "delay", "play_effect()", m.delay), Ref<CanvasItemMotion>(), "play_effect(): duration and delay take milliseconds (500) or a string (\"500ms\").");
	m.strength = p_options.get("strength", 1.0);
	m.direction = p_effect == SNAME("shake") ? Vector2(1, 0) : Vector2(0, -1);
	if (p_options.has("direction")) {
		m.direction = Vector2(p_options["direction"]).normalized();
	}
	m.repeat = MAX(0, (int)p_options.get("repeat", 1));
	// Ten coins that land one after another pop the counter ten times, not ten times as far.
	const uint64_t key = p_body->get_key();
	const LocalVector<Ref<CanvasItemMotion>> before(active);
	for (const Ref<CanvasItemMotion> &other : before) {
		if (other->running && other->is_effect && other->effect == p_effect && other->items[0].body && other->items[0].body->is_alive() && other->items[0].body->get_key() == key) {
			other->cancel();
		}
	}
	m.running = true;
	// Only things that do not move stay with reduced motion: a soft flash is fine.
	m.instant = p_reduced && p_effect != SNAME("flash");
	if (!m.instant && m.duration > 0) {
		LocalVector<Pose> poses;
		const int count = CLAMP((int)Math::ceil(m.duration * 60), 12, 120);
		for (int i = 0; i <= count; i++) {
			poses.push_back(m._pose_at(real_t(i) / count));
		}
		m.self_playing = p_body->play_poses(poses, m.duration, m.delay, m.repeat);
	}
	active.push_back(motion);
	return motion;
}

CanvasItemMotion::Pose CanvasItemMotion::_pose_at(real_t p_t) const {
	Pose pose;
	if (const Callable *own = effects.getptr(effect)) {
		const Variant result = own->call(p_t, strength, direction);
		ERR_FAIL_COND_V_MSG(result.get_type() != Variant::DICTIONARY, pose, vformat("The effect \"%s\" must return a Dictionary with any of position, rotation, scale and modulate.", effect));
		const Dictionary d = result;
		pose.offset = d.get("position", Vector2());
		pose.rotation = d.get("rotation", 0.0);
		const Variant scale = d.get("scale", Vector2(1, 1));
		pose.scale = scale.is_num() ? Vector2(scale, scale) : Vector2(scale);
		pose.modulate = d.get("modulate", Color(1, 1, 1, 1));
		return pose;
	}
	if (p_t <= 0 || p_t >= 1) {
		return pose;
	}
	if (effect == SNAME("bounce")) {
		const real_t split = 0.62;
		const real_t u = p_t < split ? p_t / split : (p_t - split) / (1 - split);
		pose.offset = direction * 10 * strength * (p_t < split ? 1 : 0.3) * 4 * u * (1 - u);
	} else if (effect == SNAME("pop")) {
		const real_t s = 1 + 0.3 * strength * Math::sin(Math::PI * Math::pow(p_t, (real_t)0.6)) * (1 - 0.5 * p_t);
		pose.scale = Vector2(s, s);
	} else if (effect == SNAME("shake")) {
		pose.offset = direction * 8 * strength * Math::sin(Math::TAU * 4 * p_t) * (1 - p_t);
	} else if (effect == SNAME("pulse")) {
		const real_t s = Math::sin(Math::PI * p_t);
		pose.scale = Vector2(1, 1) * (1 + 0.1 * strength * s * s);
	} else if (effect == SNAME("flash")) {
		const real_t f = 1 + 1.5 * strength * (1 - p_t) * (1 - p_t);
		pose.modulate = Color(f, f, f, 1);
	}
	return pose;
}

void CanvasItemMotion::register_effect(const StringName &p_name, const Callable &p_callable) {
	ERR_FAIL_COND_MSG(p_name.is_empty() || !p_callable.is_valid(), "An effect needs a name and a Callable.");
	effects[p_name] = p_callable;
}

void CanvasItemMotion::unregister_effect(const StringName &p_name) {
	effects.erase(p_name);
}

PackedStringArray CanvasItemMotion::get_effect_names() {
	PackedStringArray names;
	for (const char *name : BUILTIN_EFFECTS) {
		names.push_back(name);
	}
	for (const KeyValue<StringName, Callable> &kv : effects) {
		if (!names.has(kv.key)) {
			names.push_back(kv.key);
		}
	}
	return names;
}

// ---------------------------------------------------------------------------------------------------------------------

// Where the target is now. One that is gone, or cannot be seen for the moment, is where it last was.
bool CanvasItemMotion::_find_target() {
	CanvasItem *owner = ObjectDB::get_instance<CanvasItem>(owner_id);
	Vector2 at;
	const Variant target = target_is_object ? Variant(ObjectDB::get_instance(target_id)) : Variant(target_canvas_position);
	if (get_window_position(target, owner, at)) {
		last_target = at;
		return true;
	}
	return false;
}

void CanvasItemMotion::_land(int p_index) {
	items[p_index].done = true;
	if (get_reference_count() > 0) {
		emit_signal(SNAME("landed"), p_index);
	}
	if (on_land.is_valid()) {
		Variant index = p_index;
		const Variant *args[1] = { &index };
		Variant result;
		Callable::CallError error;
		bool valid = false;
		const int wanted = on_land.get_argument_count(&valid);
		on_land.callp(args, valid && wanted == 0 ? 0 : 1, result, error);
		if (error.error != Callable::CallError::CALL_OK) {
			ERR_PRINT("translate_to(): on_land: " + Variant::get_callable_error_text(on_land, args, 1, error));
		}
	}
}

void CanvasItemMotion::_end(bool p_completed) {
	if (!running) {
		return;
	}
	running = false;
	for (Item &item : items) {
		if (item.body) {
			memdelete(item.body);
			item.body = nullptr;
		}
	}
	emit_signal(SNAME("finished"), p_completed);
}

void CanvasItemMotion::_advance(double p_delta) {
	if (!running || paused) {
		return;
	}
	if (is_effect) {
		Body *body = items[0].body;
		if (!body->is_alive()) {
			_end(false);
			return;
		}
		if (!body->can_process()) {
			return;
		}
		elapsed += p_delta;
		const double total = delay + duration * repeat;
		if (instant || duration <= 0 || (repeat > 0 && elapsed >= total)) {
			if (!self_playing) {
				body->apply_pose(Pose());
			}
			_end(true);
			return;
		}
		if (!self_playing && elapsed >= delay) {
			body->apply_pose(_pose_at(Math::fmod(elapsed - delay, duration) / duration));
		}
		return;
	}

	elapsed += p_delta;
	const Ref<CanvasItemMotion> keep(this); // A callback may let go of the last reference.
	bool all_done = true;
	for (uint32_t i = 0; i < items.size() && running; i++) {
		if (items[i].done) {
			continue;
		}
		Item &item = items[i];
		if (!item.body->is_alive()) {
			_end(false);
			return;
		}
		if (!item.body->can_process()) {
			elapsed -= p_delta;
			return;
		}
		const double local = elapsed - item.delay;
		if (local < 0 && !instant) {
			all_done = false;
			continue;
		}
		if (!item.started) {
			item.started = true;
			if (!from_set) {
				item.body->get_start(item.start); // It may have moved while it waited.
			}
			item.body->set_shown(!instant);
		}
		const real_t t = instant || duration <= 0 ? 1.0 : MIN(local / duration, 1.0);
		const real_t e = easing.sample(t);
		Vector2 at = item.start.lerp(last_target, e);
		const real_t middle = 4 * t * (1 - t);
		if (arc != 0 && middle > 0) {
			const Vector2 way = (last_target - item.start).normalized();
			const Vector2 across = way.is_zero_approx() ? Vector2(0, -1) : Vector2(way.y, -way.x) * item.side;
			at += across * arc * middle;
		}
		at += item.bulge * middle;
		item.body->apply(at, Math::lerp((real_t)1, end_scale, e), end_rotation * e, Math::lerp((real_t)1, end_opacity, CLAMP(e, (real_t)0, (real_t)1)));
		if (t >= 1) {
			item.body->set_shown(false);
			_land(i);
		} else {
			all_done = false;
		}
	}
	if (running && all_done) {
		_end(true);
	}
}

void CanvasItemMotion::process_all(double p_delta) {
	if (!active.is_empty()) {
		const LocalVector<Ref<CanvasItemMotion>> now(active); // One may start another.
		// All targets first: asking where one is on a page that a motion has just changed would lay the page out again.
		for (const Ref<CanvasItemMotion> &motion : now) {
			if (motion->running && !motion->is_effect) {
				motion->_find_target();
			}
		}
		for (const Ref<CanvasItemMotion> &motion : now) {
			motion->_advance(p_delta);
		}
	}
	for (uint32_t i = 0; i < active.size();) {
		if (active[i]->running) {
			i++;
		} else {
			active.remove_at(i);
		}
	}
	if (adapter.flush) {
		adapter.flush();
	}
}

void CanvasItemMotion::finalize() {
	for (const Ref<CanvasItemMotion> &motion : active) {
		motion->running = false;
	}
	active.clear();
	effects.clear();
}

double CanvasItemMotion::get_progress() const {
	if (!running) {
		return 1;
	}
	double total = delay + duration * MAX(1, repeat);
	if (!is_effect && !items.is_empty()) {
		total = items[items.size() - 1].delay + duration;
	}
	return total > 0 ? CLAMP(elapsed / total, 0.0, 1.0) : 1.0;
}

void CanvasItemMotion::pause() {
	ERR_FAIL_COND_MSG(self_playing, "An effect on a page's element cannot be paused: pause the page's animations.");
	paused = true;
}

void CanvasItemMotion::resume() {
	paused = false;
}

void CanvasItemMotion::finish() {
	if (!running) {
		return;
	}
	paused = false;
	const Ref<CanvasItemMotion> keep(this);
	if (is_effect && items[0].body->is_alive()) {
		items[0].body->restore();
	}
	instant = true;
	if (!is_effect) {
		_find_target();
	}
	_advance(0);
	if (running) {
		_end(true); // It stands still because the tree is paused.
	}
	if (adapter.flush) {
		adapter.flush();
	}
}

void CanvasItemMotion::cancel() {
	if (!running) {
		return;
	}
	const Ref<CanvasItemMotion> keep(this);
	for (Item &item : items) {
		if (item.body && item.body->is_alive()) {
			item.body->restore();
		}
	}
	_end(false);
	if (adapter.flush) {
		adapter.flush();
	}
}

void CanvasItemMotion::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_running"), &CanvasItemMotion::is_running);
	ClassDB::bind_method(D_METHOD("get_progress"), &CanvasItemMotion::get_progress);
	ClassDB::bind_method(D_METHOD("pause"), &CanvasItemMotion::pause);
	ClassDB::bind_method(D_METHOD("resume"), &CanvasItemMotion::resume);
	ClassDB::bind_method(D_METHOD("is_paused"), &CanvasItemMotion::is_paused);
	ClassDB::bind_method(D_METHOD("finish"), &CanvasItemMotion::finish);
	ClassDB::bind_method(D_METHOD("cancel"), &CanvasItemMotion::cancel);
	ClassDB::bind_static_method("CanvasItemMotion", D_METHOD("register_effect", "name", "effect"), &CanvasItemMotion::register_effect);
	ClassDB::bind_static_method("CanvasItemMotion", D_METHOD("unregister_effect", "name"), &CanvasItemMotion::unregister_effect);
	ClassDB::bind_static_method("CanvasItemMotion", D_METHOD("get_effect_names"), &CanvasItemMotion::get_effect_names);

	ADD_SIGNAL(MethodInfo("landed", PropertyInfo(Variant::INT, "index")));
	ADD_SIGNAL(MethodInfo("finished", PropertyInfo(Variant::BOOL, "completed")));
}

// ---------------------------------------------------------------------------------------------------------------------

static constexpr int PICTURE_LAYER = 1000;

CanvasLayer *CanvasItemPicture::get_layer(Viewport *p_window) {
	static const StringName meta = "_canvas_item_pictures";
	if (p_window->has_meta(meta)) {
		if (CanvasLayer *layer = ObjectDB::get_instance<CanvasLayer>(ObjectID(uint64_t(p_window->get_meta(meta))))) {
			return layer;
		}
	}
	CanvasLayer *layer = memnew(CanvasLayer);
	layer->set_layer(PICTURE_LAYER);
	layer->set_name("CanvasItemPictures");
	p_window->set_meta(meta, uint64_t(layer->get_instance_id()));
	// Later this frame: the window may be busy adding the scene this is called from.
	callable_mp((Node *)p_window, &Node::add_child).call_deferred(layer, false, Node::INTERNAL_MODE_BACK);
	return layer;
}

CanvasItemPicture::CanvasItemPicture(Viewport *p_window, CanvasItem *p_item, const Transform2D &p_to_window, const Vector2 &p_size) {
	CanvasLayer *layer = get_layer(p_window);
	layer_id = layer->get_instance_id();
	Node2D *holder = memnew(Node2D);
	holder_id = holder->get_instance_id();
	holder->set_physics_interpolation_mode(Node::PHYSICS_INTERPOLATION_MODE_OFF);
	Vector2 size = p_size;
	if (Node2D *node = Object::cast_to<Node2D>(p_item)) {
		node->set_transform(Transform2D());
		node->set_z_index(0);
	} else if (Control *control = Object::cast_to<Control>(p_item)) {
		if (size == Vector2()) {
			size = control->get_size();
		}
		control->set_anchors_preset(Control::PRESET_TOP_LEFT);
		control->set_rotation(0);
		control->set_scale(Vector2(1, 1));
		control->set_offset_transform_enabled(false);
		control->set_position(Vector2());
		control->set_size(size);
		middle = size * 0.5;
	}
	p_item->set_visible(true);
	holder->add_child(p_item);
	layer->add_child(holder);
	shape = p_to_window;
	start = p_to_window.xform(middle);
	shape.columns[2] = Vector2();
	apply(start, 1, 0, 1);
}

CanvasItem *CanvasItemPicture::get_holder() const {
	return ObjectDB::get_instance<CanvasItem>(holder_id);
}

bool CanvasItemPicture::is_alive() const {
	return get_holder() != nullptr;
}

bool CanvasItemPicture::can_process() const {
	const CanvasItem *holder = get_holder();
	return !holder->is_inside_tree() || holder->can_process();
}

bool CanvasItemPicture::get_start(Vector2 &r_position) const {
	r_position = start;
	return true;
}

void CanvasItemPicture::apply(const Vector2 &p_position, real_t p_scale, real_t p_rotation, real_t p_opacity) {
	Node2D *holder = Object::cast_to<Node2D>(get_holder());
	Transform2D xform = Transform2D(p_rotation, Vector2(p_scale, p_scale), 0, Vector2()) * shape;
	xform.columns[2] = p_position - xform.basis_xform(middle);
	holder->set_transform(xform);
	holder->set_modulate(Color(1, 1, 1, p_opacity));
}

void CanvasItemPicture::set_shown(bool p_shown) {
	get_holder()->set_visible(p_shown);
}

CanvasItemPicture::~CanvasItemPicture() {
	if (CanvasItem *holder = get_holder()) {
		holder->hide();
		holder->queue_free();
	}
}

CanvasItemMotion::~CanvasItemMotion() {
	for (Item &item : items) {
		if (item.body) {
			memdelete(item.body);
		}
	}
}
