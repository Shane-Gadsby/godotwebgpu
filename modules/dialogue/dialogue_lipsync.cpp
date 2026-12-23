/**************************************************************************/
/*  dialogue_lipsync.cpp                                                  */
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

#include "dialogue_lipsync.h"

#include "dialogue_actor.h"
#include "dialogue_runner.h"
#include "dialogue_voice_bank.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/2d/node_2d.h"
#ifndef _3D_DISABLED
#include "scene/3d/mesh_instance_3d.h"
#endif

static int _shape_slot(const String &p_shape) {
	const String names = "ABCDEFGHX";
	return p_shape.length() == 1 ? names.find(p_shape) : -1;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Sources

void DialogueLipSync::_disconnect_sources() {
	DialogueActor *a = Object::cast_to<DialogueActor>(ObjectDB::get_instance(actor_id));
	if (a) {
		a->disconnect(SNAME("voice_started"), callable_mp(this, &DialogueLipSync::_on_actor_voice_started));
		a->disconnect(SNAME("voice_finished"), callable_mp(this, &DialogueLipSync::_on_voice_finished));
		a->disconnect(SNAME("bark_ended"), callable_mp(this, &DialogueLipSync::_on_bark_ended));
		a->set_mouth_state("X", 0.0f);
	}
	DialogueRunner *r = Object::cast_to<DialogueRunner>(ObjectDB::get_instance(runner_id));
	if (r) {
		r->disconnect(SNAME("voice_started"), callable_mp(this, &DialogueLipSync::_on_runner_voice_started));
		r->disconnect(SNAME("voice_finished"), callable_mp(this, &DialogueLipSync::_on_voice_finished));
		r->disconnect(SNAME("voice_missing"), callable_mp(this, &DialogueLipSync::_on_voice_missing));
		r->disconnect(SNAME("finished"), callable_mp(this, &DialogueLipSync::_on_runner_finished));
		r->disconnect(SNAME("choices_presented"), callable_mp(this, &DialogueLipSync::_on_runner_choices));
		r->set_mouth_state("X", 0.0f);
	}
	actor_id = ObjectID();
	runner_id = ObjectID();
}

void DialogueLipSync::attach_actor(DialogueActor *p_actor) {
	DialogueRunner *keep = Object::cast_to<DialogueRunner>(ObjectDB::get_instance(runner_id));
	_disconnect_sources();
	if (keep) {
		attach_runner(keep);
	}
	if (!p_actor) {
		return;
	}
	actor_id = p_actor->get_instance_id();
	p_actor->connect(SNAME("voice_started"), callable_mp(this, &DialogueLipSync::_on_actor_voice_started));
	p_actor->connect(SNAME("voice_finished"), callable_mp(this, &DialogueLipSync::_on_voice_finished));
	p_actor->connect(SNAME("bark_ended"), callable_mp(this, &DialogueLipSync::_on_bark_ended));
}

void DialogueLipSync::attach_runner(DialogueRunner *p_runner) {
	DialogueActor *keep = Object::cast_to<DialogueActor>(ObjectDB::get_instance(actor_id));
	_disconnect_sources();
	if (keep) {
		attach_actor(keep);
	}
	if (!p_runner) {
		return;
	}
	runner_id = p_runner->get_instance_id();
	p_runner->connect(SNAME("voice_started"), callable_mp(this, &DialogueLipSync::_on_runner_voice_started));
	p_runner->connect(SNAME("voice_finished"), callable_mp(this, &DialogueLipSync::_on_voice_finished));
	p_runner->connect(SNAME("voice_missing"), callable_mp(this, &DialogueLipSync::_on_voice_missing));
	p_runner->connect(SNAME("finished"), callable_mp(this, &DialogueLipSync::_on_runner_finished));
	p_runner->connect(SNAME("choices_presented"), callable_mp(this, &DialogueLipSync::_on_runner_choices));
}

void DialogueLipSync::_connect_sources() {
	DialogueActor *a = nullptr;
	if (!actor_path.is_empty()) {
		a = Object::cast_to<DialogueActor>(get_node_or_null(actor_path));
	} else {
		a = Object::cast_to<DialogueActor>(get_parent());
	}
	if (a) {
		attach_actor(a);
	}
	if (!runner_path.is_empty()) {
		DialogueRunner *r = Object::cast_to<DialogueRunner>(get_node_or_null(runner_path));
		if (r) {
			attach_runner(r);
		}
	}
}

void DialogueLipSync::set_actor(const NodePath &p_path) {
	actor_path = p_path;
	if (is_inside_tree()) {
		_connect_sources();
	}
}

void DialogueLipSync::set_runner(const NodePath &p_path) {
	runner_path = p_path;
	if (is_inside_tree()) {
		_connect_sources();
	}
}

void DialogueLipSync::set_enabled(bool p_on) {
	enabled = p_on;
	if (!enabled) {
		stop();
	}
}

void DialogueLipSync::_start_line(const String &p_line_id, const Ref<AudioStream> &p_stream, const Ref<DialogueVoiceBank> &p_bank, const String &p_locale) {
	if (!enabled) {
		return;
	}
	if (playing && p_line_id == line_id && time < 0.05) {
		return; // an actor and the runner it plays for both announce the same line
	}
	Ref<DialogueLipSyncTrack> found;
	if (p_bank.is_valid()) {
		found = p_bank->get_lipsync(p_line_id, p_locale);
	}
	play(p_line_id, p_stream, found);
}

void DialogueLipSync::_on_actor_voice_started(const String &p_line_id, const Ref<AudioStream> &p_stream) {
	const DialogueActor *a = Object::cast_to<DialogueActor>(ObjectDB::get_instance(actor_id));
	ERR_FAIL_NULL(a);
	_start_line(p_line_id, p_stream, a->get_effective_voice_bank(), a->get_voice_locale());
}

void DialogueLipSync::_on_runner_voice_started(const String &p_line_id, const Ref<AudioStream> &p_stream) {
	const DialogueRunner *r = Object::cast_to<DialogueRunner>(ObjectDB::get_instance(runner_id));
	ERR_FAIL_NULL(r);
	_start_line(p_line_id, p_stream, r->get_voice_bank(), r->get_voice_locale());
}

void DialogueLipSync::_on_voice_finished(const String &p_line_id) {
	if (p_line_id == line_id) {
		stop();
	}
}

void DialogueLipSync::_on_voice_missing(const String &p_line_id) {
	stop(); // the new line has no audio: the mouth of the last one is shut
}

void DialogueLipSync::_on_runner_finished(const String &p_reason) {
	stop();
}

void DialogueLipSync::_on_runner_choices(const Array &p_choices) {
	stop();
}

void DialogueLipSync::_on_bark_ended(const Dictionary &p_line, bool p_interrupted) {
	if (p_interrupted) {
		stop();
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// Playing

void DialogueLipSync::play(const String &p_line_id, const Ref<AudioStream> &p_stream, const Ref<DialogueLipSyncTrack> &p_track) {
	Ref<DialogueLipSyncTrack> use = p_track;
	if (use.is_null() && loudness_fallback && p_stream.is_valid()) {
		use = DialogueLipSyncTrack::from_stream(p_stream);
	}
	if (use.is_null()) {
		stop(); // a line with nothing to follow keeps the mouth shut
		return;
	}
	line_id = p_line_id;
	play_track(use, 0.0);
}

void DialogueLipSync::play_track(const Ref<DialogueLipSyncTrack> &p_track, double p_from) {
	ERR_FAIL_COND(p_track.is_null());
	track = p_track;
	time = p_from;
	playing = true;
	emit_signal(SNAME("line_started"), line_id, track->is_loudness_based());
	advance(0.0);
	_update_process();
}

void DialogueLipSync::stop() {
	if (!playing && shape == "X" && open == 0.0f) {
		return;
	}
	const bool was = playing;
	playing = false;
	for (int i = 0; i < 9; i++) {
		shape_weights[i] = i == 8 ? 1.0f : 0.0f;
	}
	_set_shape("X", 0.0f);
	_apply(); // a shut mouth, in the same frame
	_update_process();
	if (was) {
		emit_signal(SNAME("line_finished"), line_id);
	}
}

void DialogueLipSync::advance(double p_delta) {
	String want_shape = "X";
	float want_open = 0.0f;
	if (playing) {
		time += p_delta;
		if (track.is_valid() && time > track->get_length() + 0.25) {
			stop();
		} else if (track.is_valid()) {
			want_shape = track->get_shape_at(time);
			want_open = track->get_open_at(time);
		}
	}
	// The mouth eases toward the shape: each shape's weight toward 1 for the current one and 0 for the rest.
	const float k = smoothing <= 0.0 ? 1.0f : 1.0f - float(Math::exp(-smoothing * p_delta));
	if (p_delta <= 0.0) {
		// the first moment of a line, or a jump
		for (int i = 0; i < 9; i++) {
			shape_weights[i] = (i == _shape_slot(want_shape)) ? 1.0f : 0.0f;
		}
		open = want_open;
	} else {
		for (int i = 0; i < 9; i++) {
			const float goal = (i == _shape_slot(want_shape)) ? 1.0f : 0.0f;
			shape_weights[i] += (goal - shape_weights[i]) * k;
		}
		open += (want_open - open) * k;
	}
	_set_shape(want_shape, open);
	_apply();
}

void DialogueLipSync::_set_shape(const String &p_shape, float p_open) {
	const bool changed = p_shape != shape;
	shape = p_shape;
	open = p_open;
	if (changed) {
		emit_signal(SNAME("shape_changed"), shape);
	}
	DialogueActor *a = Object::cast_to<DialogueActor>(ObjectDB::get_instance(actor_id));
	if (a) {
		a->set_mouth_state(shape, open);
	}
	DialogueRunner *r = Object::cast_to<DialogueRunner>(ObjectDB::get_instance(runner_id));
	if (r) {
		r->set_mouth_state(shape, open);
	}
}

void DialogueLipSync::_apply() {
#ifndef _3D_DISABLED
	if (!mesh_path.is_empty() && is_inside_tree()) {
		MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(get_node_or_null(mesh_path));
		if (mesh) {
			if (!open_blend_shape.is_empty()) {
				const int idx = mesh->find_blend_shape_by_name(open_blend_shape);
				if (idx >= 0) {
					mesh->set_blend_shape_value(idx, open);
				}
			}
			static const char *letters = "ABCDEFGHX";
			for (int i = 0; i < 9; i++) {
				const String letter = String::chr(letters[i]);
				if (!blend_shapes.has(letter)) {
					continue;
				}
				const Variant target = blend_shapes[letter];
				// A name, or a dictionary of names and how far each goes.
				if (target.get_type() == Variant::DICTIONARY) {
					const Dictionary d = target;
					const Array keys = d.keys();
					for (int k = 0; k < keys.size(); k++) {
						const int idx = mesh->find_blend_shape_by_name(String(keys[k]));
						if (idx >= 0) {
							mesh->set_blend_shape_value(idx, shape_weights[i] * float(d[keys[k]]));
						}
					}
				} else {
					const int idx = mesh->find_blend_shape_by_name(String(target));
					if (idx >= 0) {
						mesh->set_blend_shape_value(idx, shape_weights[i]);
					}
				}
			}
		}
	}
#endif
	if (!sprite_path.is_empty() && is_inside_tree()) {
		Node *sprite = get_node_or_null(sprite_path);
		if (sprite) {
			int frame = _shape_slot(shape); // the sheet runs A to H, then X
			if (frames.has(shape)) {
				frame = frames[shape];
			}
			if (frame >= 0) {
				sprite->set("frame", frame);
			}
		}
	}
}

void DialogueLipSync::_update_process() {
	set_process(is_inside_tree() && playing);
}

void DialogueLipSync::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_connect_sources();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_disconnect_sources();
			playing = false;
			track.unref();
		} break;
		case NOTIFICATION_PROCESS: {
			advance(get_process_delta_time());
		} break;
	}
}

void DialogueLipSync::_bind_methods() {
	ClassDB::bind_method(D_METHOD("play", "line_id", "stream", "track"), &DialogueLipSync::play, DEFVAL(Ref<DialogueLipSyncTrack>()));
	ClassDB::bind_method(D_METHOD("play_track", "track", "from"), &DialogueLipSync::play_track, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("stop"), &DialogueLipSync::stop);
	ClassDB::bind_method(D_METHOD("is_playing"), &DialogueLipSync::is_playing);
	ClassDB::bind_method(D_METHOD("advance", "delta"), &DialogueLipSync::advance);
	ClassDB::bind_method(D_METHOD("get_shape"), &DialogueLipSync::get_shape);
	ClassDB::bind_method(D_METHOD("get_open"), &DialogueLipSync::get_open);
	ClassDB::bind_method(D_METHOD("get_mouth_class"), &DialogueLipSync::get_mouth_class);
	ClassDB::bind_method(D_METHOD("get_track"), &DialogueLipSync::get_track);
	ClassDB::bind_method(D_METHOD("get_line_id"), &DialogueLipSync::get_line_id);
	ClassDB::bind_method(D_METHOD("get_time"), &DialogueLipSync::get_time);
	ClassDB::bind_method(D_METHOD("attach_actor", "actor"), &DialogueLipSync::attach_actor);
	ClassDB::bind_method(D_METHOD("attach_runner", "runner"), &DialogueLipSync::attach_runner);

	ClassDB::bind_method(D_METHOD("set_actor", "path"), &DialogueLipSync::set_actor);
	ClassDB::bind_method(D_METHOD("get_actor"), &DialogueLipSync::get_actor);
	ClassDB::bind_method(D_METHOD("set_runner", "path"), &DialogueLipSync::set_runner);
	ClassDB::bind_method(D_METHOD("get_runner"), &DialogueLipSync::get_runner);
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &DialogueLipSync::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &DialogueLipSync::is_enabled);
	ClassDB::bind_method(D_METHOD("set_loudness_fallback", "enabled"), &DialogueLipSync::set_loudness_fallback);
	ClassDB::bind_method(D_METHOD("is_loudness_fallback"), &DialogueLipSync::is_loudness_fallback);
	ClassDB::bind_method(D_METHOD("set_smoothing", "rate"), &DialogueLipSync::set_smoothing);
	ClassDB::bind_method(D_METHOD("get_smoothing"), &DialogueLipSync::get_smoothing);
	ClassDB::bind_method(D_METHOD("set_mesh", "path"), &DialogueLipSync::set_mesh);
	ClassDB::bind_method(D_METHOD("get_mesh"), &DialogueLipSync::get_mesh);
	ClassDB::bind_method(D_METHOD("set_blend_shapes", "map"), &DialogueLipSync::set_blend_shapes);
	ClassDB::bind_method(D_METHOD("get_blend_shapes"), &DialogueLipSync::get_blend_shapes);
	ClassDB::bind_method(D_METHOD("set_open_blend_shape", "name"), &DialogueLipSync::set_open_blend_shape);
	ClassDB::bind_method(D_METHOD("get_open_blend_shape"), &DialogueLipSync::get_open_blend_shape);
	ClassDB::bind_method(D_METHOD("set_sprite", "path"), &DialogueLipSync::set_sprite);
	ClassDB::bind_method(D_METHOD("get_sprite"), &DialogueLipSync::get_sprite);
	ClassDB::bind_method(D_METHOD("set_frames", "frames"), &DialogueLipSync::set_frames);
	ClassDB::bind_method(D_METHOD("get_frames"), &DialogueLipSync::get_frames);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "actor", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "DialogueActor"), "set_actor", "get_actor");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "runner", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "DialogueRunner"), "set_runner", "get_runner");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "loudness_fallback"), "set_loudness_fallback", "is_loudness_fallback");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "smoothing", PROPERTY_HINT_RANGE, "0,100,0.5,or_greater,suffix:/s"), "set_smoothing", "get_smoothing");
	ADD_GROUP("Blend shapes", "");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "mesh", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "MeshInstance3D"), "set_mesh", "get_mesh");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "blend_shapes"), "set_blend_shapes", "get_blend_shapes");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "open_blend_shape"), "set_open_blend_shape", "get_open_blend_shape");
	ADD_GROUP("Sprite", "");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "sprite", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Sprite2D,Sprite3D,AnimatedSprite2D,AnimatedSprite3D"), "set_sprite", "get_sprite");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "frames"), "set_frames", "get_frames");
	ADD_GROUP("", "");
	const uint32_t ro = PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_READ_ONLY;
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "shape", PROPERTY_HINT_NONE, "", ro), "", "get_shape");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "open", PROPERTY_HINT_NONE, "", ro), "", "get_open");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "mouth_class", PROPERTY_HINT_NONE, "", ro), "", "get_mouth_class");

	ADD_SIGNAL(MethodInfo("shape_changed", PropertyInfo(Variant::STRING, "shape")));
	ADD_SIGNAL(MethodInfo("line_started", PropertyInfo(Variant::STRING, "line_id"), PropertyInfo(Variant::BOOL, "from_loudness")));
	ADD_SIGNAL(MethodInfo("line_finished", PropertyInfo(Variant::STRING, "line_id")));
}
