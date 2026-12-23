/**************************************************************************/
/*  dialogue_staging.cpp                                                  */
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

#include "dialogue_staging.h"

#include "dialogue_actor.h"
#include "dialogue_barks.h"
#include "dialogue_runner.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/2d/camera_2d.h"
#include "scene/2d/node_2d.h"
#include "scene/main/viewport.h"
#ifndef _3D_DISABLED
#include "scene/3d/camera_3d.h"
#include "scene/3d/node_3d.h"
#endif

// The framings. `mode` is how the camera finds its place: "front" stands in front of the speaker (on the line to the other party when
// there is one), "over_shoulder" stands behind the other party and looks past them, "two_shot" stands to the side of both.
// 3D: `distance` and `side` in metres (the camera's place), `height` the camera's height above the speaker's feet, `look_height` where it looks,
// `fov` in degrees (0 keeps the camera's own). 2D: `zoom` (bigger is closer) and `offset` (where the camera looks, from the actor).
static Dictionary _default_framing(const String &p_name) {
	Dictionary d;
	d["mode"] = "front";
	d["fov"] = 0.0;
	d["offset"] = Vector2(0, -40);
	if (p_name == "wide") {
		d["distance"] = 6.0;
		d["height"] = 2.4;
		d["side"] = 1.5;
		d["look_height"] = 1.2;
		d["zoom"] = 0.9;
	} else if (p_name == "medium") {
		d["distance"] = 3.2;
		d["height"] = 1.7;
		d["side"] = 0.6;
		d["look_height"] = 1.4;
		d["zoom"] = 1.4;
	} else if (p_name == "close_up") {
		d["distance"] = 1.5;
		d["height"] = 1.65;
		d["side"] = 0.2;
		d["look_height"] = 1.62;
		d["zoom"] = 2.2;
		d["offset"] = Vector2(0, -70);
	} else if (p_name == "over_shoulder") {
		d["mode"] = "over_shoulder";
		d["distance"] = 1.3;
		d["height"] = 1.7;
		d["side"] = 0.45;
		d["look_height"] = 1.55;
		d["zoom"] = 1.8;
	} else if (p_name == "two_shot") {
		d["mode"] = "two_shot";
		d["distance"] = 3.5;
		d["height"] = 1.8;
		d["side"] = 0.0;
		d["look_height"] = 1.4;
		d["zoom"] = 1.2;
	} else {
		return Dictionary();
	}
	return d;
}

static const char *FRAMING_NAMES[] = { "wide", "medium", "close_up", "over_shoulder", "two_shot", nullptr };

Dictionary DialogueStaging::_preset(const String &p_name) const {
	Dictionary base = _default_framing(p_name);
	if (framings.has(p_name)) {
		const Variant custom = framings[p_name];
		if (custom.get_type() == Variant::DICTIONARY) {
			if (base.is_empty()) {
				base = _default_framing("medium"); // a framing the game made up keeps what it does not set
			}
			base.merge(custom, true);
		}
	}
	return base;
}

PackedStringArray DialogueStaging::get_framing_names() const {
	PackedStringArray out;
	for (int i = 0; FRAMING_NAMES[i]; i++) {
		out.push_back(FRAMING_NAMES[i]);
	}
	const Array keys = framings.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String k = keys[i];
		if (!out.has(k)) {
			out.push_back(k);
		}
	}
	return out;
}

PackedStringArray DialogueStaging::get_builtin_cues() const {
	PackedStringArray out;
	out.push_back("face_each_other");
	out.push_back("look_at");
	out.push_back("camera");
	out.push_back("camera_reset");
	out.push_back("shot");
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Finding things

DialogueActor *DialogueStaging::_find_actor(const String &p_who) const {
	String id = p_who;
	if (id == "speaker") {
		id = speaker;
	} else if (id == "listener") {
		id = listener;
	}
	if (id.is_empty() || !DialogueBarks::get_singleton()) {
		return nullptr;
	}
	const Array found = DialogueBarks::get_singleton()->get_actors(id);
	for (int i = 0; i < found.size(); i++) {
		DialogueActor *a = Object::cast_to<DialogueActor>(found[i]);
		if (a && a->is_inside_tree()) {
			return a;
		}
	}
	return nullptr;
}

Node *DialogueStaging::_target_node(const String &p_what) const {
	if (p_what == "camera") {
#ifndef _3D_DISABLED
		if (Camera3D *c3 = _camera_3d()) {
			return c3;
		}
#endif
		return _camera_2d();
	}
	DialogueActor *a = _find_actor(p_what);
	return a ? a->get_actor_node() : nullptr;
}

Camera3D *DialogueStaging::_camera_3d() const {
#ifndef _3D_DISABLED
	if (!is_inside_tree()) {
		return nullptr;
	}
	if (!camera_3d_path.is_empty()) {
		return Object::cast_to<Camera3D>(get_node_or_null(camera_3d_path));
	}
	return get_viewport() ? get_viewport()->get_camera_3d() : nullptr;
#else
	return nullptr;
#endif
}

Camera2D *DialogueStaging::_camera_2d() const {
	if (!is_inside_tree()) {
		return nullptr;
	}
	if (!camera_2d_path.is_empty()) {
		return Object::cast_to<Camera2D>(get_node_or_null(camera_2d_path));
	}
	return get_viewport() ? get_viewport()->get_camera_2d() : nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Framing

Transform3D DialogueStaging::get_framing_transform(const String &p_preset, const String &p_actor, const String &p_other) const {
#ifndef _3D_DISABLED
	const Dictionary preset = _preset(p_preset);
	DialogueActor *actor = _find_actor(p_actor);
	ERR_FAIL_COND_V(preset.is_empty() || !actor, Transform3D());
	const Node3D *node = Object::cast_to<Node3D>(actor->get_actor_node());
	ERR_FAIL_NULL_V(node, Transform3D());
	DialogueActor *other_actor = p_other.is_empty() ? nullptr : _find_actor(p_other);
	const Node3D *other = other_actor ? Object::cast_to<Node3D>(other_actor->get_actor_node()) : nullptr;

	const Vector3 up(0, 1, 0);
	const Vector3 at = node->get_global_position();
	const real_t distance = preset.get("distance", 3.0);
	const real_t height = preset.get("height", 1.7);
	const real_t side = preset.get("side", 0.0);
	const real_t look_height = preset.get("look_height", 1.4);
	const String mode = preset.get("mode", "front");

	auto flat_dir = [&](Vector3 p_from, Vector3 p_to, Vector3 p_fallback) {
		Vector3 d = p_to - p_from;
		d.y = 0;
		if (d.length_squared() < 1e-6) {
			d = p_fallback;
			d.y = 0;
		}
		if (d.length_squared() < 1e-6) {
			d = Vector3(0, 0, 1);
		}
		return d.normalized();
	};
	const Vector3 forward = -node->get_global_transform().basis.get_column(2);

	Vector3 camera;
	Vector3 look;
	if (mode == "over_shoulder" && other) {
		const Vector3 other_at = other->get_global_position();
		const Vector3 dir = flat_dir(other_at, at, forward); // from the listener to the speaker
		const Vector3 right = dir.cross(up).normalized();
		camera = other_at - dir * distance + right * side + up * height;
		look = at + up * look_height;
	} else if (mode == "two_shot" && other) {
		const Vector3 other_at = other->get_global_position();
		const Vector3 mid = (at + other_at) * 0.5;
		Vector3 flat = other_at - at;
		flat.y = 0;
		const Vector3 dir = flat_dir(at, other_at, forward);
		const Vector3 perp = dir.cross(up).normalized();
		const real_t d = MAX(distance, (real_t)flat.length() * 1.6);
		camera = mid + perp * d + dir * side + up * height;
		look = mid + up * look_height;
	} else {
		const Vector3 dir = other ? flat_dir(at, other->get_global_position(), forward) : flat_dir(at, at + forward, forward);
		const Vector3 right = dir.cross(up).normalized();
		camera = at + dir * distance + right * side + up * height;
		look = at + up * look_height;
	}
	Transform3D t;
	t.origin = camera;
	return t.looking_at(look, up);
#else
	return Transform3D();
#endif
}

// ---------------------------------------------------------------------------------------------------------------------------
// The camera

void DialogueStaging::_save_camera(bool p_3d) {
	if (camera_saved) {
		return;
	}
#ifndef _3D_DISABLED
	if (p_3d) {
		Camera3D *c = _camera_3d();
		if (!c) {
			return;
		}
		saved_xf = c->get_global_transform();
		saved_fov = c->get_fov();
		saved_camera = c->get_instance_id();
		saved_is_3d = true;
		camera_saved = true;
		return;
	}
#endif
	Camera2D *c2 = _camera_2d();
	if (!c2) {
		return;
	}
	saved_pos = c2->get_global_position();
	saved_zoom = c2->get_zoom();
	saved_camera = c2->get_instance_id();
	saved_is_3d = false;
	camera_saved = true;
}

void DialogueStaging::_begin_move(const Move &p_move) {
	move = p_move;
	move.active = true;
	move.elapsed = 0.0;
	if (move.duration <= 0.0) {
		_apply_move(0.0); // a cut lands now
	}
	_update_process();
}

bool DialogueStaging::move_camera(const String &p_preset, const String &p_actor, const String &p_other, double p_time) {
	DialogueActor *actor = _find_actor(p_actor);
	const Dictionary preset = _preset(p_preset);
	if (!actor || preset.is_empty()) {
		return false;
	}
	const double duration = p_time < 0.0 ? camera_time : p_time;
	Move m;
	m.duration = duration;
#ifndef _3D_DISABLED
	if (Object::cast_to<Node3D>(actor->get_actor_node())) {
		Camera3D *cam = _camera_3d();
		if (!cam) {
			return false;
		}
		_save_camera(true);
		m.is_3d = true;
		m.camera = cam->get_instance_id();
		m.from_3d = cam->get_global_transform();
		m.to_3d = get_framing_transform(p_preset, p_actor, p_other);
		m.from_fov = cam->get_fov();
		const real_t fov = preset.get("fov", 0.0);
		m.to_fov = fov > 0.0 ? fov : m.from_fov;
		_begin_move(m);
		emit_signal(SNAME("camera_moved"), p_preset, actor->get_speaker_id());
		return true;
	}
#endif
	Node2D *n2 = Object::cast_to<Node2D>(actor->get_actor_node());
	Camera2D *cam2 = _camera_2d();
	if (!n2 || !cam2) {
		return false;
	}
	_save_camera(false);
	m.is_3d = false;
	m.camera = cam2->get_instance_id();
	m.from_pos = cam2->get_global_position();
	m.from_zoom = cam2->get_zoom();
	Vector2 centre = n2->get_global_position() + Vector2(preset.get("offset", Vector2(0, -40)));
	real_t zoom = preset.get("zoom", 1.4);
	const String mode = preset.get("mode", "front");
	DialogueActor *other_actor = p_other.is_empty() ? nullptr : _find_actor(p_other);
	const Node2D *other = other_actor ? Object::cast_to<Node2D>(other_actor->get_actor_node()) : nullptr;
	if (mode == "two_shot" && other) {
		centre = (n2->get_global_position() + other->get_global_position()) * 0.5 + Vector2(preset.get("offset", Vector2(0, -40)));
		const real_t span = Math::abs(n2->get_global_position().x - other->get_global_position().x) + 600.0;
		const real_t width = get_viewport() ? get_viewport()->get_visible_rect().size.x : 1152.0;
		zoom = MIN(zoom, width / span);
	}
	m.to_pos = centre;
	m.to_zoom = Vector2(zoom, zoom);
	_begin_move(m);
	emit_signal(SNAME("camera_moved"), p_preset, actor->get_speaker_id());
	return true;
}

void DialogueStaging::reset_camera(double p_time) {
	stop_shot();
	camera_manual = false;
	if (!camera_saved) {
		return;
	}
	const double duration = p_time < 0.0 ? camera_time : p_time;
	Move m;
	m.duration = duration;
	m.is_3d = saved_is_3d;
	m.camera = saved_camera;
#ifndef _3D_DISABLED
	if (saved_is_3d) {
		Camera3D *c = Object::cast_to<Camera3D>(ObjectDB::get_instance(saved_camera));
		if (!c) {
			camera_saved = false;
			return;
		}
		m.from_3d = c->get_global_transform();
		m.to_3d = saved_xf;
		m.from_fov = c->get_fov();
		m.to_fov = saved_fov;
		camera_saved = false;
		_begin_move(m);
		return;
	}
#endif
	Camera2D *c2 = Object::cast_to<Camera2D>(ObjectDB::get_instance(saved_camera));
	if (!c2) {
		camera_saved = false;
		return;
	}
	m.from_pos = c2->get_global_position();
	m.from_zoom = c2->get_zoom();
	m.to_pos = saved_pos;
	m.to_zoom = saved_zoom;
	camera_saved = false;
	_begin_move(m);
}

void DialogueStaging::advance(double p_delta) {
	_apply_move(p_delta);
	if (!shot_name.is_empty()) {
		_step_shot(p_delta);
	}
}

void DialogueStaging::_apply_move(double p_delta) {
	if (move.active) {
		move.elapsed += p_delta;
		const real_t raw = move.duration <= 0.0 ? 1.0 : CLAMP(move.elapsed / move.duration, 0.0, 1.0);
		const real_t k = raw * raw * (3.0 - 2.0 * raw); // ease in and out
		Object *cam = ObjectDB::get_instance(move.camera);
#ifndef _3D_DISABLED
		if (Camera3D *c3 = Object::cast_to<Camera3D>(cam)) {
			Transform3D t;
			t.basis = Basis(move.from_3d.basis.get_rotation_quaternion().slerp(move.to_3d.basis.get_rotation_quaternion(), k));
			t.origin = move.from_3d.origin.lerp(move.to_3d.origin, k);
			c3->set_global_transform(t);
			if (move.to_fov != move.from_fov) {
				c3->set_fov(Math::lerp(move.from_fov, move.to_fov, k));
			}
		} else
#endif
				if (Camera2D *c2 = Object::cast_to<Camera2D>(cam)) {
			c2->set_global_position(move.from_pos.lerp(move.to_pos, k));
			c2->set_zoom(move.from_zoom.lerp(move.to_zoom, k));
		}
		if (raw >= 1.0) {
			move.active = false;
			_update_process();
			emit_signal(SNAME("camera_arrived"));
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// Shots

bool DialogueStaging::play_shot(const String &p_name) {
	if (!shots.has(p_name)) {
		WARN_PRINT(vformat("DialogueStaging: there is no shot `%s`.", p_name));
		return false;
	}
	Variant v = shots[p_name];
	Array steps;
	if (v.get_type() == Variant::ARRAY) {
		steps = v;
	} else if (v.get_type() == Variant::DICTIONARY) {
		steps.push_back(v);
	}
	if (steps.is_empty()) {
		return false;
	}
	stop_shot();
	shot_name = p_name;
	shot_steps = steps;
	shot_index = 0;
	camera_manual = true; // a shot is the game's staging: the speaker is not followed while it plays
	emit_signal(SNAME("shot_started"), p_name);
	_start_shot_step();
	_update_process();
	return true;
}

void DialogueStaging::_start_shot_step() {
	while (shot_index < shot_steps.size()) {
		const Variant s = shot_steps[shot_index];
		if (s.get_type() != Variant::DICTIONARY) {
			shot_index++;
			continue;
		}
		const Dictionary step = s;
		const double time = step.has("time") ? double(step["time"]) : -1.0;
		const bool ok = move_camera(step.get("preset", "medium"), step.get("actor", "speaker"), step.get("other", ""), step.has("cut") && bool(step["cut"]) ? 0.0 : time);
		if (!ok) {
			WARN_PRINT(vformat("DialogueStaging: shot `%s` step %d has no actor or camera to frame; skipped.", shot_name, shot_index));
			shot_index++;
			continue;
		}
		shot_wait = step.get("hold", 2.0);
		return;
	}
	const String done = shot_name;
	shot_name = String();
	shot_steps.clear();
	emit_signal(SNAME("shot_finished"), done);
	_update_process();
}

void DialogueStaging::_step_shot(double p_delta) {
	shot_wait -= p_delta;
	if (shot_wait <= 0.0) {
		shot_index++;
		_start_shot_step();
	}
}

void DialogueStaging::stop_shot() {
	if (shot_name.is_empty()) {
		return;
	}
	const String done = shot_name;
	shot_name = String();
	shot_steps.clear();
	emit_signal(SNAME("shot_finished"), done);
	_update_process();
}

// ---------------------------------------------------------------------------------------------------------------------------
// Facing

void DialogueStaging::look_at(const String &p_who, const String &p_what) {
	DialogueActor *actor = _find_actor(p_who);
	if (!actor) {
		return;
	}
	if (p_what.is_empty() || p_what == "none") {
		return;
	}
	Node *target = _target_node(p_what);
	if (target) {
		actor->face_toward(target);
	}
}

void DialogueStaging::face_each_other(const PackedStringArray &p_who) {
	if (p_who.size() < 2) {
		return;
	}
	for (int i = 0; i < p_who.size(); i++) {
		// The first one faces the second; everyone else faces the first.
		look_at(p_who[i], i == 0 ? p_who[1] : p_who[0]);
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// The runner

void DialogueStaging::reset_conversation() {
	participants.clear();
	speaker = String();
	listener = String();
	camera_manual = false;
}

void DialogueStaging::_on_started(const String &p_file, const String &p_node) {
	reset_conversation();
}

void DialogueStaging::_on_line_started(const Dictionary &p_line) {
	const String who = p_line.get("speaker", "");
	if (who.is_empty()) {
		return;
	}
	if (who != speaker) {
		if (!speaker.is_empty()) {
			listener = speaker;
		}
		speaker = who;
	}
	if (!participants.has(who)) {
		participants.push_back(who);
	}
	if (listener.is_empty()) {
		for (const String &p : participants) {
			if (p != speaker) {
				listener = p;
				break;
			}
		}
	}
	if (builtin_cues && auto_face) {
		for (const String &p : participants) {
			if (p != speaker) {
				look_at(p, speaker);
			}
		}
		if (!listener.is_empty()) {
			look_at(speaker, listener);
		}
	}
	if (builtin_cues && auto_camera && !camera_manual) {
		move_camera(auto_framing, speaker, listener);
	}
}

void DialogueStaging::_on_finished(const String &p_reason) {
	stop_shot();
	if (restore_camera) {
		reset_camera();
	}
	reset_conversation();
}

void DialogueStaging::_on_cue(const String &p_name, const Array &p_args) {
	if (handlers.has(p_name)) {
		const Callable &c = handlers[p_name];
		if (c.is_valid()) {
			c.call(p_args);
		}
		emit_signal(SNAME("cue_handled"), p_name, p_args, false);
		return;
	}
	bool handled = false;
	if (GDVIRTUAL_CALL(_handle_cue, p_name, p_args, handled) && handled) {
		emit_signal(SNAME("cue_handled"), p_name, p_args, false);
		return;
	}
	if (!builtin_cues) {
		return;
	}
	if (handle_builtin_cue(p_name, p_args)) {
		emit_signal(SNAME("cue_handled"), p_name, p_args, true);
	}
}

bool DialogueStaging::handle_builtin_cue(const String &p_name, const Array &p_args) {
	Vector<String> a;
	for (int i = 0; i < p_args.size(); i++) {
		a.push_back(String(p_args[i]));
	}
	if (p_name == "face_each_other") {
		if (a.size() < 2) {
			WARN_PRINT("DialogueStaging: `cue face_each_other` needs two actors.");
			return true;
		}
		PackedStringArray who;
		for (const String &s : a) {
			who.push_back(s);
		}
		face_each_other(who);
		return true;
	}
	if (p_name == "look_at") {
		if (a.size() < 2) {
			WARN_PRINT("DialogueStaging: `cue look_at` needs an actor and what it looks at.");
			return true;
		}
		look_at(a[0], a[1]);
		return true;
	}
	if (p_name == "camera_reset") {
		reset_camera(a.size() > 0 && a[0].is_valid_float() ? a[0].to_float() : (a.size() > 0 && a[0] == "cut" ? 0.0 : -1.0));
		return true;
	}
	if (p_name == "camera") {
		if (a.is_empty()) {
			WARN_PRINT("DialogueStaging: `cue camera` needs a framing (`camera close_up marra`).");
			return true;
		}
		if (a[0] == "auto") {
			stop_shot();
			camera_manual = false;
			if (auto_camera && !speaker.is_empty()) {
				move_camera(auto_framing, speaker, listener);
			}
			return true;
		}
		String actor = "speaker";
		String other;
		double time = -1.0;
		int names = 0;
		for (int i = 1; i < a.size(); i++) {
			if (a[i] == "cut") {
				time = 0.0;
			} else if (a[i].is_valid_float()) {
				time = a[i].to_float();
			} else if (names == 0) {
				actor = a[i];
				names++;
			} else if (names == 1) {
				other = a[i];
				names++;
			}
		}
		if (other.is_empty() && actor != "speaker") {
			// The other party is who talks to this one: the listener when the actor is the speaker, else the speaker.
			other = actor == speaker ? listener : speaker;
		} else if (other.is_empty()) {
			other = listener;
		}
		stop_shot();
		camera_manual = true;
		if (!move_camera(a[0], actor, other, time)) {
			WARN_PRINT(vformat("DialogueStaging: `cue camera %s` found no actor `%s`, no camera, or no framing of that name.", a[0], actor));
		}
		return true;
	}
	if (p_name == "shot") {
		if (a.is_empty()) {
			WARN_PRINT("DialogueStaging: `cue shot` needs the name of a shot.");
			return true;
		}
		play_shot(a[0]);
		return true;
	}
	return false;
}

void DialogueStaging::set_cue_handler(const String &p_cue, const Callable &p_handler) {
	if (p_handler.is_valid()) {
		handlers[p_cue] = p_handler;
	} else {
		handlers.erase(p_cue);
	}
}

void DialogueStaging::clear_cue_handler(const String &p_cue) {
	handlers.erase(p_cue);
}

void DialogueStaging::_connect_runner() {
	_disconnect_runner();
	DialogueRunner *r = Object::cast_to<DialogueRunner>(is_inside_tree() ? get_node_or_null(runner_path) : nullptr);
	if (r) {
		attach(r);
	}
}

void DialogueStaging::_disconnect_runner() {
	DialogueRunner *r = Object::cast_to<DialogueRunner>(ObjectDB::get_instance(runner_id));
	if (r) {
		r->disconnect(SNAME("cue"), callable_mp(this, &DialogueStaging::_on_cue));
		r->disconnect(SNAME("started"), callable_mp(this, &DialogueStaging::_on_started));
		r->disconnect(SNAME("line_started"), callable_mp(this, &DialogueStaging::_on_line_started));
		r->disconnect(SNAME("finished"), callable_mp(this, &DialogueStaging::_on_finished));
	}
	runner_id = ObjectID();
}

void DialogueStaging::attach(DialogueRunner *p_runner) {
	_disconnect_runner();
	if (!p_runner) {
		return;
	}
	runner_id = p_runner->get_instance_id();
	p_runner->connect(SNAME("cue"), callable_mp(this, &DialogueStaging::_on_cue));
	p_runner->connect(SNAME("started"), callable_mp(this, &DialogueStaging::_on_started));
	p_runner->connect(SNAME("line_started"), callable_mp(this, &DialogueStaging::_on_line_started));
	p_runner->connect(SNAME("finished"), callable_mp(this, &DialogueStaging::_on_finished));
}

void DialogueStaging::set_runner(const NodePath &p_path) {
	runner_path = p_path;
	if (is_inside_tree()) {
		_connect_runner();
	}
}

void DialogueStaging::_update_process() {
	set_process(is_inside_tree() && (move.active || !shot_name.is_empty()));
}

void DialogueStaging::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (!runner_path.is_empty()) {
				_connect_runner();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_disconnect_runner();
		} break;
		case NOTIFICATION_PROCESS: {
			advance(get_process_delta_time());
		} break;
	}
}

void DialogueStaging::_bind_methods() {
	ClassDB::bind_method(D_METHOD("handle_builtin_cue", "name", "args"), &DialogueStaging::handle_builtin_cue);
	ClassDB::bind_method(D_METHOD("face_each_other", "who"), &DialogueStaging::face_each_other);
	ClassDB::bind_method(D_METHOD("look_at", "who", "what"), &DialogueStaging::look_at);
	ClassDB::bind_method(D_METHOD("move_camera", "framing", "actor", "other", "time"), &DialogueStaging::move_camera, DEFVAL("speaker"), DEFVAL(String()), DEFVAL(-1.0));
	ClassDB::bind_method(D_METHOD("get_framing_transform", "framing", "actor", "other"), &DialogueStaging::get_framing_transform, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("play_shot", "name"), &DialogueStaging::play_shot);
	ClassDB::bind_method(D_METHOD("stop_shot"), &DialogueStaging::stop_shot);
	ClassDB::bind_method(D_METHOD("is_shot_playing"), &DialogueStaging::is_shot_playing);
	ClassDB::bind_method(D_METHOD("get_current_shot"), &DialogueStaging::get_current_shot);
	ClassDB::bind_method(D_METHOD("reset_camera", "time"), &DialogueStaging::reset_camera, DEFVAL(-1.0));
	ClassDB::bind_method(D_METHOD("is_camera_moving"), &DialogueStaging::is_camera_moving);
	ClassDB::bind_method(D_METHOD("advance", "delta"), &DialogueStaging::advance);
	ClassDB::bind_method(D_METHOD("set_cue_handler", "cue", "handler"), &DialogueStaging::set_cue_handler);
	ClassDB::bind_method(D_METHOD("clear_cue_handler", "cue"), &DialogueStaging::clear_cue_handler);
	ClassDB::bind_method(D_METHOD("has_cue_handler", "cue"), &DialogueStaging::has_cue_handler);
	ClassDB::bind_method(D_METHOD("get_builtin_cues"), &DialogueStaging::get_builtin_cues);
	ClassDB::bind_method(D_METHOD("get_framing_names"), &DialogueStaging::get_framing_names);
	ClassDB::bind_method(D_METHOD("get_speaker"), &DialogueStaging::get_speaker);
	ClassDB::bind_method(D_METHOD("get_listener"), &DialogueStaging::get_listener);
	ClassDB::bind_method(D_METHOD("get_participants"), &DialogueStaging::get_participants);
	ClassDB::bind_method(D_METHOD("reset_conversation"), &DialogueStaging::reset_conversation);
	ClassDB::bind_method(D_METHOD("attach", "runner"), &DialogueStaging::attach);

	ClassDB::bind_method(D_METHOD("set_runner", "path"), &DialogueStaging::set_runner);
	ClassDB::bind_method(D_METHOD("get_runner"), &DialogueStaging::get_runner);
	ClassDB::bind_method(D_METHOD("set_camera_3d", "path"), &DialogueStaging::set_camera_3d);
	ClassDB::bind_method(D_METHOD("get_camera_3d"), &DialogueStaging::get_camera_3d_path);
	ClassDB::bind_method(D_METHOD("set_camera_2d", "path"), &DialogueStaging::set_camera_2d);
	ClassDB::bind_method(D_METHOD("get_camera_2d"), &DialogueStaging::get_camera_2d_path);
	ClassDB::bind_method(D_METHOD("set_builtin_cues", "enabled"), &DialogueStaging::set_builtin_cues);
	ClassDB::bind_method(D_METHOD("get_builtin_cues_enabled"), &DialogueStaging::get_builtin_cues_enabled);
	ClassDB::bind_method(D_METHOD("set_auto_face", "enabled"), &DialogueStaging::set_auto_face);
	ClassDB::bind_method(D_METHOD("get_auto_face"), &DialogueStaging::get_auto_face);
	ClassDB::bind_method(D_METHOD("set_auto_camera", "enabled"), &DialogueStaging::set_auto_camera);
	ClassDB::bind_method(D_METHOD("get_auto_camera"), &DialogueStaging::get_auto_camera);
	ClassDB::bind_method(D_METHOD("set_auto_framing", "framing"), &DialogueStaging::set_auto_framing);
	ClassDB::bind_method(D_METHOD("get_auto_framing"), &DialogueStaging::get_auto_framing);
	ClassDB::bind_method(D_METHOD("set_camera_time", "seconds"), &DialogueStaging::set_camera_time);
	ClassDB::bind_method(D_METHOD("get_camera_time"), &DialogueStaging::get_camera_time);
	ClassDB::bind_method(D_METHOD("set_restore_camera", "enabled"), &DialogueStaging::set_restore_camera);
	ClassDB::bind_method(D_METHOD("get_restore_camera"), &DialogueStaging::get_restore_camera);
	ClassDB::bind_method(D_METHOD("set_framings", "framings"), &DialogueStaging::set_framings);
	ClassDB::bind_method(D_METHOD("get_framings"), &DialogueStaging::get_framings);
	ClassDB::bind_method(D_METHOD("set_shots", "shots"), &DialogueStaging::set_shots);
	ClassDB::bind_method(D_METHOD("get_shots"), &DialogueStaging::get_shots);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "runner", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "DialogueRunner"), "set_runner", "get_runner");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "builtin_cues"), "set_builtin_cues", "get_builtin_cues_enabled");
	ADD_GROUP("Automatic", "auto_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_face"), "set_auto_face", "get_auto_face");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_camera"), "set_auto_camera", "get_auto_camera");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "auto_framing"), "set_auto_framing", "get_auto_framing");
	ADD_GROUP("Camera", "camera_");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "camera_3d", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Camera3D"), "set_camera_3d", "get_camera_3d");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "camera_2d", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Camera2D"), "set_camera_2d", "get_camera_2d");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "camera_time", PROPERTY_HINT_RANGE, "0,10,0.05,or_greater,suffix:s"), "set_camera_time", "get_camera_time");
	ADD_GROUP("", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "restore_camera"), "set_restore_camera", "get_restore_camera");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "framings"), "set_framings", "get_framings");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "shots"), "set_shots", "get_shots");

	ADD_SIGNAL(MethodInfo("cue_handled", PropertyInfo(Variant::STRING, "name"), PropertyInfo(Variant::ARRAY, "args"), PropertyInfo(Variant::BOOL, "builtin")));
	ADD_SIGNAL(MethodInfo("camera_moved", PropertyInfo(Variant::STRING, "framing"), PropertyInfo(Variant::STRING, "speaker_id")));
	ADD_SIGNAL(MethodInfo("camera_arrived"));
	ADD_SIGNAL(MethodInfo("shot_started", PropertyInfo(Variant::STRING, "name")));
	ADD_SIGNAL(MethodInfo("shot_finished", PropertyInfo(Variant::STRING, "name")));

	GDVIRTUAL_BIND(_handle_cue, "name", "args");
}
