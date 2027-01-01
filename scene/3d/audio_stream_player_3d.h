/**************************************************************************/
/*  audio_stream_player_3d.h                                              */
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

#include "core/templates/fixed_vector.h"
#include "scene/3d/node_3d.h"
#include "servers/audio/audio_reflections.h"
#include "servers/audio/audio_server_constants.h"
#include "servers/audio/audio_server_enums.h"

#ifndef PHYSICS_3D_DISABLED
class Area3D;
#endif // PHYSICS_3D_DISABLED
struct AudioFrame;
class AudioStream;
class AudioStreamPlayback;
class AudioStreamPlayerInternal;
struct AudioOcclusionQuery;
class VelocityTracker3D;

class AudioStreamPlayer3D : public Node3D {
	GDCLASS(AudioStreamPlayer3D, Node3D);

public:
	enum AttenuationModel {
		ATTENUATION_INVERSE_DISTANCE,
		ATTENUATION_INVERSE_SQUARE_DISTANCE,
		ATTENUATION_LOGARITHMIC,
		ATTENUATION_DISABLED,
	};

	enum DopplerTracking {
		DOPPLER_TRACKING_DISABLED,
		DOPPLER_TRACKING_IDLE_STEP,
		DOPPLER_TRACKING_PHYSICS_STEP
	};

private:
	enum {
		MAX_OUTPUTS = 8,
		MAX_INTERSECT_AREAS = 32

	};

	static constexpr int64_t VOLUME_VECTOR_SIZE = AuSC::MAX_CHANNELS_PER_BUS;

	AudioStreamPlayerInternal *internal = nullptr;

	SafeNumeric<float> setplay{ -1.0 };
	Ref<AudioStreamPlayback> setplayback;

	AttenuationModel attenuation_model = ATTENUATION_INVERSE_DISTANCE;
	float unit_size = 10.0;
	float max_db = 3.0;
	// Internally used to take doppler tracking into account.
	float actual_pitch_scale = 1.0;

	uint64_t last_mix_count = -1;
	bool force_update_panning = false;

	static void _calc_output_vol(const Vector3 &source_dir, real_t tightness, FixedVector<AudioFrame, VOLUME_VECTOR_SIZE> &output);
	static AudioFrame _calc_output_vol_stereo(const Vector3 &source_dir, real_t panning_strength);

#ifndef PHYSICS_3D_DISABLED
	void _calc_reverb_vol(Area3D *area, Vector3 listener_area_pos, const FixedVector<AudioFrame, VOLUME_VECTOR_SIZE> &direct_path_vol, FixedVector<AudioFrame, VOLUME_VECTOR_SIZE> &reverb_vol);
#endif // PHYSICS_3D_DISABLED

	static void _listener_changed_cb(void *self) { reinterpret_cast<AudioStreamPlayer3D *>(self)->force_update_panning = true; }

	void _set_playing(bool p_enable);
	bool _is_active() const;
	StringName _get_actual_bus();
#ifndef PHYSICS_3D_DISABLED
	Area3D *_get_overriding_area();
#endif // PHYSICS_3D_DISABLED
	Vector<AudioFrame> _update_panning();

	uint32_t area_mask = 0;

	AuSE::PlaybackType playback_type = AuSE::PlaybackType::PLAYBACK_TYPE_DEFAULT;

	bool emission_angle_enabled = false;
	float emission_angle = 45.0;
	float emission_angle_filter_attenuation_db = -12.0;
	float attenuation_filter_cutoff_hz = 5000.0;
	float attenuation_filter_db = -24.0;

	float linear_attenuation = 0;

	float max_distance = 0.0;
	bool was_further_than_max_distance_last_frame = false;

	Ref<VelocityTracker3D> velocity_tracker;

	DopplerTracking doppler_tracking = DOPPLER_TRACKING_DISABLED;

	float _get_attenuation_db(float p_distance) const;

	float panning_strength = 1.0f;
	bool use_hrtf = true;
	// What the last _update_panning() decided, for a playback that starts after it.
	bool hrtf_applied = false;
	Vector3 hrtf_direction;
	// Dynamic occlusion: what the tracer last measured for this sound (a cutoff of 0: nothing yet), and the Stream or
	// Sample playbacks are told in _update_panning().
	bool use_occlusion = true;
	float occlusion_gain = 1.0f;
	float occlusion_cutoff_hz = 0.0f;
	float occlusion_low_gain = 1.0f;
	// Early reflections: the echoes the tracer last found, for which listener, and whether the server has any taps.
	bool use_early_reflections = true;
	AudioReflections::Slots reflection_slots;
	ObjectID reflection_listener;
	AudioReflections::Taps reflection_taps;
	bool reflections_sent = false;
	void _apply_reflections(const Ref<AudioStreamPlayback> &p_playback);
	// Diffraction: how far round the sound comes to the listener named (AudioDiffraction::get_bend()); zero: straight.
	Vector3 diffraction_bend;
	ObjectID diffraction_listener;
	void _apply_occlusion(const Ref<AudioStreamPlayback> &p_playback);
	// Path-traced reverb: the send (the sound at its own volume, without the distance, times reverb_send) the last
	// _update_panning() chose.
	bool use_reverb = true;
	float reverb_send = 1.0f;
	float reverb_send_gain = 0.0f;
	// The reverb zone it sends to: 0 is the listener's room, another is the room of its own that the tracer found this sound in.
	int reverb_zone = 0;
	// In a zone of its own: the share of that room's tail that reaches the listener (1 behind a wall, where the occlusion
	// already says how much comes through; less through a door, design 3.9), and what the listener's room gets, the
	// sound as it arrives there (its distance attenuation, the nearest listener's).
	float reverb_aperture = 1.0f;
	float reverb_coupling = 0.0f;
	// The bus the sound plays on (the player's, or an Area3D's override), whose volume, mute and solo scale the send.
	StringName reverb_source_bus;
	float _get_reverb_own_send() const;
	float _get_reverb_listener_send() const;
	void _apply_reverb(const Ref<AudioStreamPlayback> &p_playback);
	float cached_global_panning_strength = 0.5f;

	/// Hash map storing the bus volumes during the panning update.
	/// This hash map is stored as member for efficiency reasons.
	HashMap<StringName, Vector<AudioFrame>> bus_volumes;

protected:
	void _notification(int p_what);
	static void _bind_methods();

	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;

#ifndef DISABLE_DEPRECATED
	bool _is_autoplay_enabled_bind_compat_86907();
	static void _bind_compatibility_methods();
#endif // DISABLE_DEPRECATED

public:
	void set_stream(Ref<AudioStream> p_stream);
	Ref<AudioStream> get_stream() const;

	void set_volume_db(float p_volume);
	float get_volume_db() const;

	void set_volume_linear(float p_volume);
	float get_volume_linear() const;

	void set_unit_size(float p_volume);
	float get_unit_size() const;

	void set_max_db(float p_boost);
	float get_max_db() const;

	void set_pitch_scale(float p_pitch_scale);
	float get_pitch_scale() const;

	void play(float p_from_pos = 0.0);
	void seek(float p_seconds);
	void stop();
	bool is_playing() const;
	float get_playback_position();

	void set_bus(const StringName &p_bus);
	StringName get_bus() const;

	void set_max_polyphony(int p_max_polyphony);
	int get_max_polyphony() const;

	void set_autoplay(bool p_enable);
	bool is_autoplay_enabled() const;

	void set_max_distance(float p_metres);
	float get_max_distance() const;

	void set_area_mask(uint32_t p_mask);
	uint32_t get_area_mask() const;

	void set_emission_angle_enabled(bool p_enable);
	bool is_emission_angle_enabled() const;

	void set_emission_angle(float p_angle);
	float get_emission_angle() const;

	void set_emission_angle_filter_attenuation_db(float p_angle_attenuation_db);
	float get_emission_angle_filter_attenuation_db() const;

	void set_attenuation_filter_cutoff_hz(float p_hz);
	float get_attenuation_filter_cutoff_hz() const;

	void set_attenuation_filter_db(float p_db);
	float get_attenuation_filter_db() const;

	void set_attenuation_model(AttenuationModel p_model);
	AttenuationModel get_attenuation_model() const;

	void set_doppler_tracking(DopplerTracking p_tracking);
	DopplerTracking get_doppler_tracking() const;

	void set_stream_paused(bool p_pause);
	bool get_stream_paused() const;

	void set_panning_strength(float p_panning_strength);
	float get_panning_strength() const;

	void set_use_hrtf(bool p_enable);
	bool is_using_hrtf() const;

	void set_use_occlusion(bool p_enable);
	bool is_using_occlusion() const;
	float get_occlusion_gain() const;
	float get_occlusion_cutoff_frequency() const;
	float get_occlusion_low_frequency_gain() const;
	void set_use_early_reflections(bool p_enable);
	bool is_using_early_reflections() const;
	TypedArray<Dictionary> get_early_reflections() const;
	bool get_reflection_query(AudioOcclusionQuery &r_query) const;
	void set_reflection_result(const AudioReflections::Slots &p_slots, ObjectID p_listener);
	Vector3 get_diffraction_direction() const;
	void set_use_reverb(bool p_enable);
	bool is_using_reverb() const;
	void set_reverb_send(float p_send);
	float get_reverb_send() const;
	int get_reverb_zone() const;
	float get_reverb_zone_send() const;
	float get_reverb_listener_send() const;
	// The tracer puts a sound in a zone (one that is not the listener's room when the sound cannot see the listener).
	void set_reverb_zone_from_tracer(int p_zone, float p_aperture = 1.0f);
	// What a sound sends to the reverb when it plays (0 when it does not): the tracer weighs rooms by it.
	float get_reverb_loudness() const;
#ifndef PHYSICS_3D_DISABLED
	// For AudioOcclusionTracer: where this sound and the listener that hears it are, or false when there is nothing to
	// trace (not playing, out of range, opted out).
	bool get_occlusion_query(AudioOcclusionQuery &r_query) const;
	// The same for AudioReverbTracer, which only needs the listener: from any sound in the tree (playing or not, heard or
	// not), so that the room is known before a sound starts.
	bool get_reverb_query(AudioOcclusionQuery &r_query) const;
	// A sound that can send to the reverb (playing or not, so that its room is known before it starts): where it is. The tracer finds which room that is.
	bool get_reverb_source_position(Vector3 &r_position) const;
	bool _get_trace_query(AudioOcclusionQuery &r_query, bool p_for_occlusion) const;
#endif
	void set_occlusion_result(float p_gain, float p_cutoff_hz, float p_low_gain = 1.0f, const Vector3 &p_bend = Vector3(), ObjectID p_listener = ObjectID());

	bool has_stream_playback();
	Ref<AudioStreamPlayback> get_stream_playback();

	AuSE::PlaybackType get_playback_type() const;
	void set_playback_type(AuSE::PlaybackType p_playback_type);

	AudioStreamPlayer3D();
	~AudioStreamPlayer3D();
};

VARIANT_ENUM_CAST(AudioStreamPlayer3D::AttenuationModel)
VARIANT_ENUM_CAST(AudioStreamPlayer3D::DopplerTracking)
