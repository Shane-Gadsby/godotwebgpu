/**************************************************************************/
/*  audio_one_shot_settings.h                                             */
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

#include "core/io/resource.h"
#include "scene/main/node.h"
#include "servers/audio/audio_server_enums.h"

// How CanvasItem.play_audio_one_shot() and Node3D.play_audio_one_shot() play a sound. Every value has the default of the
// player it sets, so a one-shot with no settings plays as a new AudioStreamPlayer2D or AudioStreamPlayer3D would.
class AudioOneShotSettings : public Resource {
	GDCLASS(AudioOneShotSettings, Resource);

	float volume_db = 0.0;
	float random_volume_offset_db = 0.0;
	float pitch_scale = 1.0;
	float random_pitch = 1.0;
	float from_position = 0.0;
	float max_distance = 0.0;
	float attenuation = 1.0;
	float unit_size = 10.0;
	float max_db = 3.0;
	int attenuation_model = 0;
	float panning_strength = 1.0;
	uint32_t area_mask = 1;
	bool follow = false;
	AuSE::PlaybackType playback_type = AuSE::PlaybackType::PLAYBACK_TYPE_DEFAULT;

protected:
	static void _bind_methods();

public:
	void set_volume_db(float p_db);
	float get_volume_db() const;
	void set_random_volume_offset_db(float p_db);
	float get_random_volume_offset_db() const;
	void set_pitch_scale(float p_scale);
	float get_pitch_scale() const;
	void set_random_pitch(float p_scale);
	float get_random_pitch() const;
	void set_from_position(float p_seconds);
	float get_from_position() const;
	void set_max_distance(float p_distance);
	float get_max_distance() const;
	void set_attenuation(float p_curve);
	float get_attenuation() const;
	void set_unit_size(float p_size);
	float get_unit_size() const;
	void set_max_db(float p_db);
	float get_max_db() const;
	void set_attenuation_model(int p_model);
	int get_attenuation_model() const;
	void set_panning_strength(float p_strength);
	float get_panning_strength() const;
	void set_area_mask(uint32_t p_mask);
	uint32_t get_area_mask() const;
	void set_follow(bool p_follow);
	bool is_follow() const;
	void set_playback_type(AuSE::PlaybackType p_type);
	AuSE::PlaybackType get_playback_type() const;

	// The volume and pitch of one play, with the random variation applied.
	float pick_volume_db() const;
	float pick_pitch_scale() const;

	// Where a one-shot from p_caller goes: under the caller when it follows it, otherwise under the caller's viewport, so it
	// plays on after the caller is freed. r_process_mode is the caller's own (resolved through its parents below the viewport), so a sound
	// from a node that runs while the game is paused plays while it is paused.
	static Node *get_one_shot_parent(Node *p_caller, bool p_follow, Node::ProcessMode &r_process_mode);
	// Adds p_player under p_parent, frees it when it finishes, and calls p_play: at once, or at the end of the frame while
	// p_parent is setting up its children (a one-shot from a _ready()).
	static void start_one_shot(Node *p_parent, Node *p_player, const Callable &p_play);
};
