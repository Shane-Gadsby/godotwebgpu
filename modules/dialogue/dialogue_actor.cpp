/**************************************************************************/
/*  dialogue_actor.cpp                                                    */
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

#include "dialogue_actor.h"

#include "dialogue_barks.h"

#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/2d/audio_stream_player_2d.h"
#include "scene/2d/node_2d.h"
#include "scene/animation/floating_text.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/control.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/node_3d.h"

// The page of a bubble over a 3D actor when the actor does not name its own: the actor is its model.
static const char *DEFAULT_BUBBLE_PAGE = R"HTML(<!DOCTYPE html>
<html><head><meta charset="utf-8"><style>
html, body { margin: 0; padding: 0; background: transparent; }
body { display: flex; align-items: flex-end; justify-content: center; height: 100vh; font-family: sans-serif; }
.bubble { position: relative; box-sizing: border-box; max-width: 94%; margin-bottom: 26px; padding: 14px 22px 16px; border-radius: 22px;
	background: #fbf6ea; color: #2a2118; border: 4px solid #2a2118; font-size: 38px; line-height: 1.2; text-align: center; opacity: 0; }
.bubble.on { opacity: 1; }
.bubble::after { content: ""; position: absolute; left: 50%; bottom: -22px; margin-left: -14px; width: 20px; height: 20px; background: #fbf6ea;
	border-right: 4px solid #2a2118; border-bottom: 4px solid #2a2118; transform: rotate(45deg); }
.who { display: block; font-size: 26px; font-weight: bold; margin-bottom: 4px; letter-spacing: 1px; }
</style></head><body>
<div class="bubble" bind:class.on="barking" bind:attr.data-mood="bubble_mood">
	<span class="who" bind:style.color="bubble_color" bind:text="speaker_name"></span>
	<span bind:html="bubble_html"></span>
</div>
</body></html>)HTML";
#endif // _3D_DISABLED

static Variant _first_position(const Variant &p_target, bool &r_3d) {
	r_3d = false;
	if (p_target.get_type() == Variant::VECTOR3) {
		r_3d = true;
		return p_target;
	}
	if (p_target.get_type() == Variant::VECTOR2) {
		return p_target;
	}
	Object *o = p_target.get_validated_object();
#ifndef _3D_DISABLED
	if (const Node3D *n3 = Object::cast_to<Node3D>(o)) {
		if (n3->is_inside_tree()) {
			r_3d = true;
			return n3->get_global_position();
		}
	}
#endif
	if (const Node2D *n2 = Object::cast_to<Node2D>(o)) {
		if (n2->is_inside_tree()) {
			return n2->get_global_position();
		}
	}
	return Variant();
}

Node *DialogueActor::_get_anchor(const NodePath &p_path) const {
	if (!is_inside_tree()) {
		return nullptr;
	}
	if (!p_path.is_empty()) {
		return get_node_or_null(p_path);
	}
	return get_parent();
}

Node *DialogueActor::get_actor_node() const {
	if (!is_inside_tree()) {
		return nullptr;
	}
	return face_node.is_empty() ? get_parent() : get_node_or_null(face_node);
}

String DialogueActor::get_actor_key() const {
	if (is_inside_tree()) {
		return String(get_path());
	}
	return String(get_name()) + ":" + speaker_id;
}

String DialogueActor::get_speaker_name() const {
	if (!display_name.is_empty()) {
		return display_name;
	}
	const String from_line = current.get("speaker_name", "");
	return from_line.is_empty() ? speaker_id.capitalize() : from_line;
}

void DialogueActor::set_display_name(const String &p_name) {
	display_name = p_name;
}

void DialogueActor::set_barks(const Array &p_barks) {
	barks = p_barks;
	if (is_inside_tree() && DialogueBarks::get_singleton() && !Engine::get_singleton()->is_editor_hint()) {
		for (int i = 0; i < barks.size(); i++) {
			Ref<DialogueResource> r = barks[i];
			if (r.is_valid()) {
				DialogueBarks::get_singleton()->add_resource(r);
			}
		}
	}
}

Vector3 DialogueActor::get_bubble_position() const {
	Node *a = _get_anchor(bubble_anchor);
#ifndef _3D_DISABLED
	if (const Node3D *n3 = Object::cast_to<Node3D>(a)) {
		return n3->get_global_transform().xform(bubble_offset);
	}
#endif
	if (const Node2D *n2 = Object::cast_to<Node2D>(a)) {
		const Vector2 p = n2->get_global_position() + bubble_offset_2d;
		return Vector3(p.x, p.y, 0);
	}
	if (const Control *c = Object::cast_to<Control>(a)) {
		const Vector2 p = c->get_global_position() + Vector2(c->get_size().x * 0.5, 0) + bubble_offset_2d;
		return Vector3(p.x, p.y, 0);
	}
	return Vector3();
}

Vector3 DialogueActor::get_voice_position() const {
	Node *a = _get_anchor(voice_anchor);
#ifndef _3D_DISABLED
	if (const Node3D *n3 = Object::cast_to<Node3D>(a)) {
		return n3->get_global_position();
	}
#endif
	if (const Node2D *n2 = Object::cast_to<Node2D>(a)) {
		const Vector2 p = n2->get_global_position();
		return Vector3(p.x, p.y, 0);
	}
	return Vector3();
}

int DialogueActor::get_bark_duration(const Dictionary &p_line) const {
	return (int)Math::round(_bark_seconds(p_line) * 1000.0);
}

double DialogueActor::_bark_seconds(const Dictionary &p_line) const {
	if (bubble_time > 0) {
		return bubble_time / 1000.0;
	}
	const String plain = p_line.get("plain", "");
	double seconds = MIN(1.2 + 0.045 * plain.length(), 12.0);
	// A line with a recording stays up as long as the recording plays.
	const String id = p_line.get("id", "");
	const Ref<DialogueVoiceBank> bank = get_effective_voice_bank();
	if (voice_enabled && bank.is_valid() && !id.is_empty()) {
		const Ref<AudioStream> stream = bank->get_stream(id, voice_locale);
		if (stream.is_valid()) {
			seconds = MAX(seconds, stream->get_length() + 0.3);
		}
	}
	return seconds;
}

String DialogueActor::can_bark(int p_priority, bool p_interrupt) const {
	if (barking) {
		if (current_hold) {
			return "hold";
		}
		if (p_priority > current_priority || (p_priority == current_priority && p_interrupt)) {
			return "ok";
		}
		return "busy";
	}
	if (quiet_remaining > 0.0 && p_priority <= last_priority) {
		return "quiet";
	}
	return "ok";
}

void DialogueActor::begin_bark(const Dictionary &p_line, int p_priority, bool p_hold, const Variant &p_listener) {
	if (barking) {
		end_bark(true);
	}
	barking = true;
	current = p_line.duplicate();
	remaining = _bark_seconds(p_line);
	current_priority = p_priority;
	current_hold = p_hold;
	quiet_remaining = 0.0;
	if (face_listener && p_listener.get_type() != Variant::NIL) {
		face_toward(p_listener);
	}
	_show_bubble();
	_start_bark_voice();
	emit_signal(SNAME("bark_started"), current);
	emit_signal(SNAME("changed"));
}

void DialogueActor::end_bark(bool p_interrupted) {
	if (!barking) {
		return;
	}
	barking = false;
	const Dictionary line = current;
	if (p_interrupted) {
		stop_voice();
	}
	last_priority = current_priority;
	quiet_remaining = p_interrupted ? 0.0 : bark_cooldown;
	_hide_bubble();
	emit_signal(SNAME("bark_ended"), line, p_interrupted);
	if (DialogueBarks::get_singleton()) {
		DialogueBarks::get_singleton()->emit_signal(SNAME("bark_finished"), this, line, p_interrupted);
	}
	if (!barking) {
		// The text stays in `current` while the bubble fades, so a page does not flash empty text.
		emit_signal(SNAME("changed"));
	}
}

void DialogueActor::stop_bark() {
	end_bark(true);
}

Dictionary DialogueActor::bark(const String &p_concept, const Variant &p_context) {
	ERR_FAIL_NULL_V(DialogueBarks::get_singleton(), Dictionary());
	return DialogueBarks::get_singleton()->bark(this, p_concept, p_context);
}

void DialogueActor::tick(double p_delta) {
	if (barking) {
		remaining -= p_delta;
		if (remaining <= 0.0) {
			end_bark(false);
		}
	} else if (quiet_remaining > 0.0) {
		quiet_remaining = MAX(quiet_remaining - p_delta, 0.0);
	}
	if (facing_active) {
		_update_facing(p_delta);
	}
	if (barking) {
		_update_bubble();
	}
}

void DialogueActor::face_toward(const Variant &p_target) {
	face_target = p_target;
	facing_active = true;
	bool is_3d = false;
	const Variant at = _first_position(p_target, is_3d);
	Node *turning = face_node.is_empty() ? get_parent() : get_node_or_null(face_node);
	if (at.get_type() == Variant::NIL || !turning) {
		return;
	}
#ifndef _3D_DISABLED
	if (is_3d) {
		if (const Node3D *n3 = Object::cast_to<Node3D>(turning)) {
			Vector3 d = Vector3(at) - n3->get_global_position();
			d.y = 0;
			emit_signal(SNAME("facing_changed"), d.normalized());
			return;
		}
	}
#endif
	if (!is_3d) {
		if (const Node2D *n2 = Object::cast_to<Node2D>(turning)) {
			emit_signal(SNAME("facing_changed"), (Vector2(at) - n2->get_global_position()).normalized());
		}
		facing_active = false; // Nothing to turn in 2D: the game flips its sprite when it hears facing_changed.
	}
}

void DialogueActor::_update_facing(double p_delta) {
#ifndef _3D_DISABLED
	Node3D *n3 = Object::cast_to<Node3D>(face_node.is_empty() ? get_parent() : get_node_or_null(face_node));
	bool is_3d = false;
	const Variant at = _first_position(face_target, is_3d);
	if (!n3 || !n3->is_inside_tree() || !is_3d) {
		facing_active = false;
		return;
	}
	Vector3 d = Vector3(at) - n3->get_global_position();
	d.y = 0;
	if (d.length_squared() < 1e-6) {
		facing_active = false;
		return;
	}
	// A model looks down -Z.
	const Vector3 forward = -n3->get_global_transform().basis.get_column(2);
	const real_t current_yaw = Math::atan2(-forward.x, -forward.z);
	const real_t wanted = Math::atan2(-d.x, -d.z);
	real_t diff = Math::fposmod(wanted - current_yaw + Math::PI, Math::TAU) - Math::PI;
	if (face_speed > 0.0) {
		const real_t step = Math::deg_to_rad(face_speed) * p_delta;
		diff = CLAMP(diff, -step, step);
	}
	n3->rotate_y(diff);
	if (Math::abs(diff) < Math::deg_to_rad(0.25)) {
		facing_active = barking && face_listener && face_target.get_type() == Variant::OBJECT; // a moving listener is followed while it talks
	}
#else
	facing_active = false;
#endif
}

// ---------------------------------------------------------------------------------------------------------------------------
// Voice-over

Ref<DialogueVoiceBank> DialogueActor::get_effective_voice_bank() const {
	if (voice_bank.is_valid()) {
		return voice_bank;
	}
	return DialogueBarks::get_singleton() ? DialogueBarks::get_singleton()->get_voice_bank() : Ref<DialogueVoiceBank>();
}

void DialogueActor::_start_bark_voice() {
	const String id = current.get("id", "");
	const Ref<DialogueVoiceBank> bank = get_effective_voice_bank();
	if (!voice_enabled || bank.is_null() || id.is_empty()) {
		return;
	}
	const Ref<AudioStream> stream = bank->get_stream(id, voice_locale);
	if (stream.is_valid()) {
		play_voice(id, stream);
	}
}

Node *DialogueActor::_get_voice_player(bool p_create) {
	Node *existing = Object::cast_to<Node>(ObjectDB::get_instance(voice_player));
	if (existing || !p_create) {
		return existing;
	}
	Node *anchor = _get_anchor(voice_anchor);
	Node *player = nullptr;
#ifndef _3D_DISABLED
	if (Object::cast_to<Node3D>(anchor)) {
		player = memnew(AudioStreamPlayer3D);
	} else
#endif
			if (Object::cast_to<Node2D>(anchor)) {
		player = memnew(AudioStreamPlayer2D);
	} else {
		player = memnew(AudioStreamPlayer);
		anchor = this; // nothing in the world to speak from: the voice is not positional
	}
	player->set_name("DialogueVoice");
	player->connect(SNAME("finished"), callable_mp(this, &DialogueActor::_on_voice_player_finished));
	anchor->add_child(player, false, INTERNAL_MODE_BACK);
	voice_player = player->get_instance_id();
	return player;
}

bool DialogueActor::play_voice(const String &p_line_id, const Ref<AudioStream> &p_stream, const StringName &p_bus) {
	if (!voice_enabled || p_stream.is_null() || !is_inside_tree()) {
		return false;
	}
	Node *player = _get_voice_player(true);
	ERR_FAIL_NULL_V(player, false);
	stop_voice();
	voice_line_id = p_line_id;
	voice_stream = p_stream;
	const StringName bus = p_bus != StringName() ? p_bus : voice_bus;
	player->set("stream", p_stream);
	player->set("bus", bus);
	emit_signal(SNAME("voice_started"), p_line_id, p_stream);
	if (voice_auto_play) {
		player->call("play");
	}
	return true;
}

void DialogueActor::stop_voice() {
	Node *player = _get_voice_player(false);
	if (player && bool(player->call("is_playing"))) {
		player->call("stop");
	}
}

bool DialogueActor::is_voice_playing() const {
	const Node *player = Object::cast_to<Node>(ObjectDB::get_instance(voice_player));
	return player && bool(const_cast<Node *>(player)->call("is_playing"));
}

void DialogueActor::_on_voice_player_finished() {
	emit_signal(SNAME("voice_finished"), voice_line_id);
}

void DialogueActor::set_mouth_state(const String &p_shape, float p_open) {
	mouth_open = p_open;
	if (p_shape != mouth_shape) {
		mouth_shape = p_shape;
		emit_signal(SNAME("changed")); // a page that binds `mouth_class` is told
	}
}

void DialogueActor::_show_bubble() {
	if (bubble_mode == BUBBLE_NONE) {
		return;
	}
	const String plain = current.get("plain", "");
	if (plain.is_empty()) {
		return;
	}
	Node *anchor = _get_anchor(bubble_anchor);
	if (!anchor || !anchor->is_inside_tree()) {
		return;
	}
#ifndef _3D_DISABLED
	if (bubble_mode == BUBBLE_HTML && !Object::cast_to<Node3D>(anchor)) {
		print_verbose("DialogueActor: an HTML bubble needs a 3D bubble anchor; showing floating text.");
	}
	if (bubble_mode == BUBBLE_HTML && Object::cast_to<Node3D>(anchor) && ClassDB::class_exists("HtmlView3D")) {
		Node3D *view = Object::cast_to<Node3D>(ObjectDB::get_instance(bubble_view));
		if (!view) {
			view = Object::cast_to<Node3D>(ClassDB::instantiate("HtmlView3D"));
			ERR_FAIL_NULL(view);
			view->set("size", bubble_size);
			view->set("resolution", bubble_resolution);
			view->set("transparent", true);
			view->set("mouse_input", false);
			view->set("consume_input", false);
			view->set("double_sided", true);
			view->set_name("DialogueBubble");
			anchor->add_child(view, false, Node::INTERNAL_MODE_BACK);
			bubble_view = view->get_instance_id();
			String page = DEFAULT_BUBBLE_PAGE;
			if (!bubble_page.is_empty()) {
				Ref<Resource> doc = ResourceLoader::load(bubble_page);
				if (doc.is_valid()) {
					view->set("document", doc);
					page = String();
				} else {
					WARN_PRINT(vformat("DialogueActor: the bubble page `%s` could not be loaded; using the built-in bubble.", bubble_page));
				}
			}
			if (!page.is_empty()) {
				view->call("load_html_string", page);
			}
			Object *hv = view->call("get_view");
			if (hv) {
				hv->set("model", this);
			}
		}
		view->set_visible(true);
		_update_bubble();
		return;
	}
#endif
	Dictionary o;
	if (!bubble_style.is_empty()) {
		o["style"] = bubble_style;
	} else {
		o["font_size"] = 30;
		o["outline_size"] = 8;
		o["motion"] = "still";
	}
	const String col = current.get("color", "");
	if (!col.is_empty() && bubble_style.is_empty()) {
		o["color"] = Color::html(col);
	}
	o["duration"] = remaining * 1000.0;
	Variant at;
	const Vector3 p = get_bubble_position();
#ifndef _3D_DISABLED
	if (Object::cast_to<Node3D>(anchor)) {
		at = p;
	} else
#endif
	{
		at = Vector2(p.x, p.y);
	}
	FloatingText::pop(plain, at, o);
}

void DialogueActor::_update_bubble() {
#ifndef _3D_DISABLED
	Node3D *view = Object::cast_to<Node3D>(ObjectDB::get_instance(bubble_view));
	if (!view || !view->is_inside_tree()) {
		return;
	}
	Node3D *anchor = Object::cast_to<Node3D>(_get_anchor(bubble_anchor));
	if (!anchor) {
		return;
	}
	// The page's bottom edge sits on the offset, so its tail points at the actor.
	const Vector3 base = anchor->get_global_transform().xform(bubble_offset + Vector3(0, bubble_size.y * 0.5, 0));
	view->set_global_position(base);
	if (bubble_billboard) {
		const Camera3D *cam = view->get_viewport() ? view->get_viewport()->get_camera_3d() : nullptr;
		if (cam) {
			const Vector3 to = cam->get_global_position() - base;
			if (to.length_squared() > 1e-6) {
				view->look_at(cam->get_global_position(), Vector3(0, 1, 0), true);
			}
		}
	}
#endif
}

void DialogueActor::_hide_bubble() {
#ifndef _3D_DISABLED
	Node3D *view = Object::cast_to<Node3D>(ObjectDB::get_instance(bubble_view));
	if (view) {
		view->set_visible(false);
	}
#endif
}

void DialogueActor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (Engine::get_singleton()->is_editor_hint() || !DialogueBarks::get_singleton()) {
				return;
			}
			DialogueBarks::get_singleton()->register_actor(this);
			for (int i = 0; i < barks.size(); i++) {
				Ref<DialogueResource> r = barks[i];
				if (r.is_valid()) {
					DialogueBarks::get_singleton()->add_resource(r);
				}
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (DialogueBarks::get_singleton()) {
				DialogueBarks::get_singleton()->unregister_actor(this);
			}
			if (barking) {
				barking = false;
				current = Dictionary();
			}
			Node *view = Object::cast_to<Node>(ObjectDB::get_instance(bubble_view));
			if (view) {
				view->queue_free();
				bubble_view = ObjectID();
			}
		} break;
	}
}

void DialogueActor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("bark", "concept", "context"), &DialogueActor::bark, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("stop_bark"), &DialogueActor::stop_bark);
	ClassDB::bind_method(D_METHOD("is_barking"), &DialogueActor::is_barking);
	ClassDB::bind_method(D_METHOD("is_quiet"), &DialogueActor::is_quiet);
	ClassDB::bind_method(D_METHOD("get_current_bark"), &DialogueActor::get_current_bark);
	ClassDB::bind_method(D_METHOD("get_bubble_position"), &DialogueActor::get_bubble_position);
	ClassDB::bind_method(D_METHOD("get_voice_position"), &DialogueActor::get_voice_position);
	ClassDB::bind_method(D_METHOD("face_toward", "target"), &DialogueActor::face_toward);
	ClassDB::bind_method(D_METHOD("get_bark_duration", "line"), &DialogueActor::get_bark_duration);
	ClassDB::bind_method(D_METHOD("get_actor_key"), &DialogueActor::get_actor_key);
	ClassDB::bind_method(D_METHOD("get_actor_node"), &DialogueActor::get_actor_node);
	ClassDB::bind_method(D_METHOD("set_mouth_state", "shape", "open"), &DialogueActor::set_mouth_state);
	ClassDB::bind_method(D_METHOD("get_mouth_shape"), &DialogueActor::get_mouth_shape);
	ClassDB::bind_method(D_METHOD("get_mouth_open"), &DialogueActor::get_mouth_open);
	ClassDB::bind_method(D_METHOD("get_mouth_class"), &DialogueActor::get_mouth_class);
	ClassDB::bind_method(D_METHOD("play_voice", "line_id", "stream", "bus"), &DialogueActor::play_voice, DEFVAL(StringName()));
	ClassDB::bind_method(D_METHOD("stop_voice"), &DialogueActor::stop_voice);
	ClassDB::bind_method(D_METHOD("is_voice_playing"), &DialogueActor::is_voice_playing);
	ClassDB::bind_method(D_METHOD("get_voice_line_id"), &DialogueActor::get_voice_line_id);
	ClassDB::bind_method(D_METHOD("get_voice_stream"), &DialogueActor::get_voice_stream);
	ClassDB::bind_method(D_METHOD("get_effective_voice_bank"), &DialogueActor::get_effective_voice_bank);
	ClassDB::bind_method(D_METHOD("set_voice_bank", "bank"), &DialogueActor::set_voice_bank);
	ClassDB::bind_method(D_METHOD("get_voice_bank"), &DialogueActor::get_voice_bank);
	ClassDB::bind_method(D_METHOD("set_voice_locale", "locale"), &DialogueActor::set_voice_locale);
	ClassDB::bind_method(D_METHOD("get_voice_locale"), &DialogueActor::get_voice_locale);
	ClassDB::bind_method(D_METHOD("set_voice_bus", "bus"), &DialogueActor::set_voice_bus);
	ClassDB::bind_method(D_METHOD("get_voice_bus"), &DialogueActor::get_voice_bus);
	ClassDB::bind_method(D_METHOD("set_voice_enabled", "enabled"), &DialogueActor::set_voice_enabled);
	ClassDB::bind_method(D_METHOD("is_voice_enabled"), &DialogueActor::is_voice_enabled);
	ClassDB::bind_method(D_METHOD("set_voice_auto_play", "enabled"), &DialogueActor::set_voice_auto_play);
	ClassDB::bind_method(D_METHOD("is_voice_auto_play"), &DialogueActor::is_voice_auto_play);

	ClassDB::bind_method(D_METHOD("set_speaker_id", "speaker_id"), &DialogueActor::set_speaker_id);
	ClassDB::bind_method(D_METHOD("get_speaker_id"), &DialogueActor::get_speaker_id);
	ClassDB::bind_method(D_METHOD("set_display_name", "display_name"), &DialogueActor::set_display_name);
	ClassDB::bind_method(D_METHOD("get_display_name"), &DialogueActor::get_display_name);
	ClassDB::bind_method(D_METHOD("set_mood", "mood"), &DialogueActor::set_mood);
	ClassDB::bind_method(D_METHOD("get_mood"), &DialogueActor::get_mood);
	ClassDB::bind_method(D_METHOD("set_barks", "barks"), &DialogueActor::set_barks);
	ClassDB::bind_method(D_METHOD("get_barks"), &DialogueActor::get_barks);
	ClassDB::bind_method(D_METHOD("set_bubble_mode", "mode"), &DialogueActor::set_bubble_mode);
	ClassDB::bind_method(D_METHOD("get_bubble_mode"), &DialogueActor::get_bubble_mode);
	ClassDB::bind_method(D_METHOD("set_bubble_anchor", "path"), &DialogueActor::set_bubble_anchor);
	ClassDB::bind_method(D_METHOD("get_bubble_anchor"), &DialogueActor::get_bubble_anchor);
	ClassDB::bind_method(D_METHOD("set_voice_anchor", "path"), &DialogueActor::set_voice_anchor);
	ClassDB::bind_method(D_METHOD("get_voice_anchor"), &DialogueActor::get_voice_anchor);
	ClassDB::bind_method(D_METHOD("set_face_node", "path"), &DialogueActor::set_face_node);
	ClassDB::bind_method(D_METHOD("get_face_node"), &DialogueActor::get_face_node);
	ClassDB::bind_method(D_METHOD("set_bubble_offset", "offset"), &DialogueActor::set_bubble_offset);
	ClassDB::bind_method(D_METHOD("get_bubble_offset"), &DialogueActor::get_bubble_offset);
	ClassDB::bind_method(D_METHOD("set_bubble_offset_2d", "offset"), &DialogueActor::set_bubble_offset_2d);
	ClassDB::bind_method(D_METHOD("get_bubble_offset_2d"), &DialogueActor::get_bubble_offset_2d);
	ClassDB::bind_method(D_METHOD("set_bubble_time", "msec"), &DialogueActor::set_bubble_time);
	ClassDB::bind_method(D_METHOD("get_bubble_time"), &DialogueActor::get_bubble_time);
	ClassDB::bind_method(D_METHOD("set_bubble_style", "style"), &DialogueActor::set_bubble_style);
	ClassDB::bind_method(D_METHOD("get_bubble_style"), &DialogueActor::get_bubble_style);
	ClassDB::bind_method(D_METHOD("set_bubble_page", "path"), &DialogueActor::set_bubble_page);
	ClassDB::bind_method(D_METHOD("get_bubble_page"), &DialogueActor::get_bubble_page);
	ClassDB::bind_method(D_METHOD("set_bubble_size", "size"), &DialogueActor::set_bubble_size);
	ClassDB::bind_method(D_METHOD("get_bubble_size"), &DialogueActor::get_bubble_size);
	ClassDB::bind_method(D_METHOD("set_bubble_resolution", "resolution"), &DialogueActor::set_bubble_resolution);
	ClassDB::bind_method(D_METHOD("get_bubble_resolution"), &DialogueActor::get_bubble_resolution);
	ClassDB::bind_method(D_METHOD("set_bubble_billboard", "billboard"), &DialogueActor::set_bubble_billboard);
	ClassDB::bind_method(D_METHOD("get_bubble_billboard"), &DialogueActor::get_bubble_billboard);
	ClassDB::bind_method(D_METHOD("set_face_listener", "face"), &DialogueActor::set_face_listener);
	ClassDB::bind_method(D_METHOD("get_face_listener"), &DialogueActor::get_face_listener);
	ClassDB::bind_method(D_METHOD("set_face_speed", "degrees_per_second"), &DialogueActor::set_face_speed);
	ClassDB::bind_method(D_METHOD("get_face_speed"), &DialogueActor::get_face_speed);
	ClassDB::bind_method(D_METHOD("set_bark_cooldown", "seconds"), &DialogueActor::set_bark_cooldown);
	ClassDB::bind_method(D_METHOD("get_bark_cooldown"), &DialogueActor::get_bark_cooldown);

	ClassDB::bind_method(D_METHOD("get_bubble_text"), &DialogueActor::get_bubble_text);
	ClassDB::bind_method(D_METHOD("get_bubble_html"), &DialogueActor::get_bubble_html);
	ClassDB::bind_method(D_METHOD("get_bubble_plain"), &DialogueActor::get_bubble_plain);
	ClassDB::bind_method(D_METHOD("get_bubble_mood"), &DialogueActor::get_bubble_mood);
	ClassDB::bind_method(D_METHOD("get_bubble_color"), &DialogueActor::get_bubble_color);
	ClassDB::bind_method(D_METHOD("get_speaker_name"), &DialogueActor::get_speaker_name);

	ADD_GROUP("Speaker", "");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "speaker_id"), "set_speaker_id", "get_speaker_id");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "display_name"), "set_display_name", "get_display_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "mood"), "set_mood", "get_mood");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "barks", PROPERTY_HINT_TYPE_STRING, vformat("%d/%d:DialogueResource", Variant::OBJECT, PROPERTY_HINT_RESOURCE_TYPE)), "set_barks", "get_barks");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "bark_cooldown", PROPERTY_HINT_RANGE, "0,60,0.1,or_greater,suffix:s"), "set_bark_cooldown", "get_bark_cooldown");
	ADD_GROUP("Bubble", "bubble_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "bubble_mode", PROPERTY_HINT_ENUM, "None,Floating Text,HTML Bubble"), "set_bubble_mode", "get_bubble_mode");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "bubble_anchor", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node3D,Node2D,Control"), "set_bubble_anchor", "get_bubble_anchor");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "bubble_offset", PROPERTY_HINT_NONE, "suffix:m"), "set_bubble_offset", "get_bubble_offset");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "bubble_offset_2d", PROPERTY_HINT_NONE, "suffix:px"), "set_bubble_offset_2d", "get_bubble_offset_2d");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "bubble_time", PROPERTY_HINT_RANGE, "0,30000,10,or_greater,suffix:ms"), "set_bubble_time", "get_bubble_time");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bubble_style"), "set_bubble_style", "get_bubble_style");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "bubble_page", PROPERTY_HINT_FILE, "*.html"), "set_bubble_page", "get_bubble_page");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "bubble_size", PROPERTY_HINT_NONE, "suffix:m"), "set_bubble_size", "get_bubble_size");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "bubble_resolution", PROPERTY_HINT_NONE, "suffix:px"), "set_bubble_resolution", "get_bubble_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "bubble_billboard"), "set_bubble_billboard", "get_bubble_billboard");
	ADD_GROUP("Voice and facing", "");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "voice_anchor", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node3D,Node2D"), "set_voice_anchor", "get_voice_anchor");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "voice_bank", PROPERTY_HINT_RESOURCE_TYPE, "DialogueVoiceBank"), "set_voice_bank", "get_voice_bank");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "voice_locale"), "set_voice_locale", "get_voice_locale");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "voice_bus"), "set_voice_bus", "get_voice_bus");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "voice_enabled"), "set_voice_enabled", "is_voice_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "voice_auto_play"), "set_voice_auto_play", "is_voice_auto_play");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "face_listener"), "set_face_listener", "get_face_listener");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "face_node", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node3D,Node2D"), "set_face_node", "get_face_node");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "face_speed", PROPERTY_HINT_RANGE, "0,2000,1,or_greater,suffix:deg/s"), "set_face_speed", "get_face_speed");
	ADD_GROUP("", "");

	// The model of a bubble page: read-only, announced by `changed`.
	const uint32_t ro = PROPERTY_USAGE_NONE;
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "barking", PROPERTY_HINT_NONE, "", ro), "", "is_barking");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "speaker_name", PROPERTY_HINT_NONE, "", ro), "", "get_speaker_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "bubble_text", PROPERTY_HINT_NONE, "", ro), "", "get_bubble_text");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "bubble_html", PROPERTY_HINT_NONE, "", ro), "", "get_bubble_html");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "bubble_plain", PROPERTY_HINT_NONE, "", ro), "", "get_bubble_plain");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "bubble_mood", PROPERTY_HINT_NONE, "", ro), "", "get_bubble_mood");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "bubble_color", PROPERTY_HINT_NONE, "", ro), "", "get_bubble_color");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "mouth_shape", PROPERTY_HINT_NONE, "", ro), "", "get_mouth_shape");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mouth_open", PROPERTY_HINT_NONE, "", ro), "", "get_mouth_open");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "mouth_class", PROPERTY_HINT_NONE, "", ro), "", "get_mouth_class");

	ADD_SIGNAL(MethodInfo("bark_started", PropertyInfo(Variant::DICTIONARY, "line")));
	ADD_SIGNAL(MethodInfo("bark_ended", PropertyInfo(Variant::DICTIONARY, "line"), PropertyInfo(Variant::BOOL, "interrupted")));
	ADD_SIGNAL(MethodInfo("facing_changed", PropertyInfo(Variant::NIL, "direction", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT)));
	ADD_SIGNAL(MethodInfo("voice_started", PropertyInfo(Variant::STRING, "line_id"), PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, "AudioStream")));
	ADD_SIGNAL(MethodInfo("voice_finished", PropertyInfo(Variant::STRING, "line_id")));
	ADD_SIGNAL(MethodInfo("changed"));

	BIND_ENUM_CONSTANT(BUBBLE_NONE);
	BIND_ENUM_CONSTANT(BUBBLE_FLOATING_TEXT);
	BIND_ENUM_CONSTANT(BUBBLE_HTML);
}
