/**************************************************************************/
/*  godot_audio.h                                                         */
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

#include <cstdint>

#ifdef __cplusplus
extern "C" {
#endif

extern int godot_audio_is_available();
extern int godot_audio_has_worklet();
extern int godot_audio_has_script_processor();
extern int godot_audio_init(int *p_mix_rate, int p_latency, void (*_state_cb)(int), void (*_latency_cb)(float));
extern void godot_audio_resume();

extern int godot_audio_input_start();
extern void godot_audio_input_stop();

// Samples. Streams and playbacks are identified by handles that AudioDriverWeb assigns.
extern void godot_audio_sample_register_stream(int p_stream_id, float *p_frames_buf, int p_frames_total, const char *p_loop_mode, int p_loop_begin, int p_loop_end, int p_loop_fade);
extern void godot_audio_sample_unregister_stream(int p_stream_id);
extern void godot_audio_sample_start(int p_playback_id, int p_stream_id, int p_bus_index, float p_offset, float p_pitch_scale, float *p_volume_ptr, bool p_paused);
extern void godot_audio_sample_stop(int p_playback_id);
extern void godot_audio_sample_set_pause(int p_playback_id, bool p_pause);
extern void godot_audio_sample_set_looping(int p_playback_id, bool p_looping);
extern double godot_audio_get_sample_playback_position(int p_playback_id);
extern void godot_audio_sample_update_pitch_scale(int p_playback_id, float p_pitch_scale);
extern void godot_audio_sample_set_volumes_linear(int p_playback_id, int *p_buses_buf, int p_buses_size, float *p_volumes_buf, int p_volumes_size);
extern void godot_audio_sample_set_highshelf(int p_playback_id, float p_gain, float p_cutoff_hz);
extern void godot_audio_sample_set_reflections(int p_playback_id, int p_bus, const float *p_delays, const float *p_volumes, int p_taps);
extern void godot_audio_sample_set_occlusion(int p_playback_id, float p_gain, float p_cutoff_hz, float p_low_gain);
extern void godot_audio_sample_set_reverb_send(int p_playback_id, float p_send, int p_zone, float p_listener_send, int p_bus);
extern void godot_audio_sample_reverb_set_impulse(int p_zone, int p_rate, int p_frames, const float *p_left, const float *p_right);
extern void godot_audio_sample_reverb_set_level(float p_level);
extern void godot_audio_sample_reverb_set_bus(int p_bus);
extern void godot_audio_sample_set_finished_callback(void (*p_callback)(int));

// HRTF panning of samples (AudioHRTFSet, servers/audio/audio_hrtf.h): the worklet's table, its quality, and one playback's direction.
extern int godot_audio_sample_has_hrtf();
extern void godot_audio_sample_hrtf_set_table(int p_rate, int p_taps, float p_ring_step_deg, int p_ring_count, const int32_t *p_ring_azimuths, const float *p_filters, int p_filter_count, const float *p_delays, int p_delay_count);
extern void godot_audio_sample_hrtf_set_quality(int p_taps, bool p_interpolate);
extern void godot_audio_sample_set_hrtf(int p_playback_id, bool p_enabled, float p_x, float p_y, float p_z);

extern void godot_audio_sample_bus_set_count(int p_count);
extern void godot_audio_sample_bus_remove(int p_index);
extern void godot_audio_sample_bus_add(int p_at_pos = -1);
extern void godot_audio_sample_bus_move(int p_bus, int p_to_pos);
extern void godot_audio_sample_bus_set_send(int p_bus, int p_send_index);
extern void godot_audio_sample_bus_set_volume_db(int p_bus, float p_volume_db);
extern void godot_audio_sample_bus_set_solo(int p_bus, bool p_enable);
extern void godot_audio_sample_bus_set_mute(int p_bus, bool p_enable);

// Worklet
typedef int32_t GodotAudioState[4];
extern int godot_audio_worklet_create(int p_channels);
extern void godot_audio_worklet_start(float *p_in_buf, int p_in_size, float *p_out_buf, int p_out_size, GodotAudioState p_state);
extern void godot_audio_worklet_start_no_threads(float *p_out_buf, int p_out_size, void (*p_out_cb)(int p_pos, int p_frames), float *p_in_buf, int p_in_size, void (*p_in_cb)(int p_pos, int p_frames));
extern int godot_audio_worklet_state_add(GodotAudioState p_state, int p_idx, int p_value);
extern int godot_audio_worklet_state_get(GodotAudioState p_state, int p_idx);
extern int godot_audio_worklet_state_wait(int32_t *p_state, int p_idx, int32_t p_expected, int p_timeout);

// Script
extern int godot_audio_script_create(int *p_buffer_size, int p_channels);
extern void godot_audio_script_start(float *p_in_buf, int p_in_size, float *p_out_buf, int p_out_size, void (*p_cb)());

#ifdef __cplusplus
}
#endif
