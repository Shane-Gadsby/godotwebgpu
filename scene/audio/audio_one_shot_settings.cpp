/**************************************************************************/
/*  audio_one_shot_settings.cpp                                           */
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

#include "audio_one_shot_settings.h"

#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/viewport.h"
#include "scene/scene_string_names.h"
#include "servers/audio/audio_server.h"

#define SETGET(m_type, m_name) \
	void AudioOneShotSettings::set_##m_name(m_type p_value) { \
		m_name = p_value; \
		emit_changed(); \
	} \
	m_type AudioOneShotSettings::get_##m_name() const { \
		return m_name; \
	}

SETGET(float, volume_db)
SETGET(float, random_volume_offset_db)
SETGET(float, pitch_scale)
SETGET(float, from_position)
SETGET(float, max_distance)
SETGET(float, attenuation)
SETGET(float, unit_size)
SETGET(float, max_db)
SETGET(int, attenuation_model)
SETGET(float, panning_strength)
SETGET(uint32_t, area_mask)
SETGET(AuSE::PlaybackType, playback_type)

#undef SETGET

void AudioOneShotSettings::set_random_pitch(float p_scale) {
	ERR_FAIL_COND_MSG(p_scale < 1.0, "random_pitch must be 1.0 (no variation) or more.");
	random_pitch = p_scale;
	emit_changed();
}

float AudioOneShotSettings::get_random_pitch() const {
	return random_pitch;
}

void AudioOneShotSettings::set_follow(bool p_follow) {
	follow = p_follow;
	emit_changed();
}

bool AudioOneShotSettings::is_follow() const {
	return follow;
}

float AudioOneShotSettings::pick_volume_db() const {
	if (random_volume_offset_db <= 0.0f) {
		return volume_db;
	}
	return volume_db + Math::random(-random_volume_offset_db, random_volume_offset_db);
}

float AudioOneShotSettings::pick_pitch_scale() const {
	if (random_pitch <= 1.0f) {
		return pitch_scale;
	}
	// As AudioStreamRandomizer: up to random_pitch times higher or lower, evenly in octaves.
	return pitch_scale * Math::pow(2.0f, Math::random(-1.0f, 1.0f) * Math::log2(random_pitch));
}

Node *AudioOneShotSettings::get_one_shot_parent(Node *p_caller, bool p_follow, Node::ProcessMode &r_process_mode) {
	r_process_mode = Node::PROCESS_MODE_INHERIT;
	if (p_follow) {
		return p_caller;
	}
	Viewport *viewport = p_caller->get_viewport();
	for (const Node *n = p_caller; n && n != viewport; n = n->get_parent()) {
		if (n->get_process_mode() != Node::PROCESS_MODE_INHERIT) {
			r_process_mode = n->get_process_mode();
			break;
		}
	}
	return viewport;
}

void AudioOneShotSettings::start_one_shot(Node *p_parent, Node *p_player, const Callable &p_play) {
	p_player->connect(SceneStringName(finished), callable_mp(p_player, &Node::queue_free));
	if (p_parent->is_setting_up_children()) {
		callable_mp(p_parent, &Node::add_child).call_deferred(p_player, false, Node::INTERNAL_MODE_DISABLED);
		p_play.call_deferred();
		return;
	}
	p_parent->add_child(p_player);
	p_play.call();
}

void AudioOneShotSettings::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_volume_db", "volume_db"), &AudioOneShotSettings::set_volume_db);
	ClassDB::bind_method(D_METHOD("get_volume_db"), &AudioOneShotSettings::get_volume_db);
	ClassDB::bind_method(D_METHOD("set_random_volume_offset_db", "offset_db"), &AudioOneShotSettings::set_random_volume_offset_db);
	ClassDB::bind_method(D_METHOD("get_random_volume_offset_db"), &AudioOneShotSettings::get_random_volume_offset_db);
	ClassDB::bind_method(D_METHOD("set_pitch_scale", "pitch_scale"), &AudioOneShotSettings::set_pitch_scale);
	ClassDB::bind_method(D_METHOD("get_pitch_scale"), &AudioOneShotSettings::get_pitch_scale);
	ClassDB::bind_method(D_METHOD("set_random_pitch", "scale"), &AudioOneShotSettings::set_random_pitch);
	ClassDB::bind_method(D_METHOD("get_random_pitch"), &AudioOneShotSettings::get_random_pitch);
	ClassDB::bind_method(D_METHOD("set_from_position", "seconds"), &AudioOneShotSettings::set_from_position);
	ClassDB::bind_method(D_METHOD("get_from_position"), &AudioOneShotSettings::get_from_position);
	ClassDB::bind_method(D_METHOD("set_max_distance", "distance"), &AudioOneShotSettings::set_max_distance);
	ClassDB::bind_method(D_METHOD("get_max_distance"), &AudioOneShotSettings::get_max_distance);
	ClassDB::bind_method(D_METHOD("set_attenuation", "curve"), &AudioOneShotSettings::set_attenuation);
	ClassDB::bind_method(D_METHOD("get_attenuation"), &AudioOneShotSettings::get_attenuation);
	ClassDB::bind_method(D_METHOD("set_unit_size", "unit_size"), &AudioOneShotSettings::set_unit_size);
	ClassDB::bind_method(D_METHOD("get_unit_size"), &AudioOneShotSettings::get_unit_size);
	ClassDB::bind_method(D_METHOD("set_max_db", "max_db"), &AudioOneShotSettings::set_max_db);
	ClassDB::bind_method(D_METHOD("get_max_db"), &AudioOneShotSettings::get_max_db);
	ClassDB::bind_method(D_METHOD("set_attenuation_model", "model"), &AudioOneShotSettings::set_attenuation_model);
	ClassDB::bind_method(D_METHOD("get_attenuation_model"), &AudioOneShotSettings::get_attenuation_model);
	ClassDB::bind_method(D_METHOD("set_panning_strength", "panning_strength"), &AudioOneShotSettings::set_panning_strength);
	ClassDB::bind_method(D_METHOD("get_panning_strength"), &AudioOneShotSettings::get_panning_strength);
	ClassDB::bind_method(D_METHOD("set_area_mask", "mask"), &AudioOneShotSettings::set_area_mask);
	ClassDB::bind_method(D_METHOD("get_area_mask"), &AudioOneShotSettings::get_area_mask);
	ClassDB::bind_method(D_METHOD("set_follow", "follow"), &AudioOneShotSettings::set_follow);
	ClassDB::bind_method(D_METHOD("is_follow"), &AudioOneShotSettings::is_follow);
	ClassDB::bind_method(D_METHOD("set_playback_type", "playback_type"), &AudioOneShotSettings::set_playback_type);
	ClassDB::bind_method(D_METHOD("get_playback_type"), &AudioOneShotSettings::get_playback_type);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_db", PROPERTY_HINT_RANGE, "-80,24,0.01,suffix:dB"), "set_volume_db", "get_volume_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "random_volume_offset_db", PROPERTY_HINT_RANGE, "0,40,0.01,suffix:dB"), "set_random_volume_offset_db", "get_random_volume_offset_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pitch_scale", PROPERTY_HINT_RANGE, "0.01,4,0.01,or_greater"), "set_pitch_scale", "get_pitch_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "random_pitch", PROPERTY_HINT_RANGE, "1,4,0.01,or_greater"), "set_random_pitch", "get_random_pitch");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "from_position", PROPERTY_HINT_RANGE, "0,60,0.01,or_greater,suffix:s"), "set_from_position", "get_from_position");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "follow"), "set_follow", "is_follow");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "playback_type", PROPERTY_HINT_ENUM, "Default,Stream,Sample"), "set_playback_type", "get_playback_type");
	ADD_GROUP("Distance", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_distance", PROPERTY_HINT_RANGE, "0,4096,0.01,or_greater"), "set_max_distance", "get_max_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "attenuation", PROPERTY_HINT_EXP_EASING, "attenuation"), "set_attenuation", "get_attenuation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "unit_size", PROPERTY_HINT_RANGE, "0.1,100,0.01,or_greater"), "set_unit_size", "get_unit_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_db", PROPERTY_HINT_RANGE, "-24,6,suffix:dB"), "set_max_db", "get_max_db");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "attenuation_model", PROPERTY_HINT_ENUM, "Inverse,Inverse Square,Logarithmic,Disabled"), "set_attenuation_model", "get_attenuation_model");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "panning_strength", PROPERTY_HINT_RANGE, "0,3,0.01,or_greater"), "set_panning_strength", "get_panning_strength");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "area_mask", PROPERTY_HINT_LAYERS_2D_PHYSICS), "set_area_mask", "get_area_mask");
}
