/**************************************************************************/
/*  audio_server.cpp                                                      */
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

#include "audio_server.h"

#include "core/config/project_settings.h"
#include "core/debugger/engine_debugger.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/scene_string_names.h"
#include "servers/audio/acoustic_material.h"
#include "servers/audio/audio_bus_layout.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_frame.h"
#include "servers/audio/effects/audio_effect_compressor.h"

#ifdef TOOLS_ENABLED
#define MARK_EDITED set_edited(true);
#else
#define MARK_EDITED
#endif

void AudioServer::_driver_process(int p_frames, int32_t *p_buffer) {
	mix_count++;
	int todo = p_frames;

#ifdef DEBUG_ENABLED
	uint64_t prof_ticks = OS::get_singleton()->get_ticks_usec();
#endif

	if (channel_count != get_channel_count()) {
		// Amount of channels changed due to a output_device change
		// reinitialize the buses channels and buffers
		init_channels_and_buffers();
	}

	ERR_FAIL_COND_MSG(buses.is_empty() && todo, "AudioServer bus count is less than 1.");
	while (todo) {
		if (to_mix == 0) {
			_mix_step();
		}

		int to_copy = MIN(to_mix, todo);

		Bus *master = buses[0];

		int from = buffer_size - to_mix;
		int from_buf = p_frames - todo;

		//master master, send to output
		int cs = master->channels.size();

		// Take away 1 from the stride, as we are manually incrementing by 1 for stereo.
		uintptr_t stride_minus_one = (cs * 2) - 1;

		for (int k = 0; k < cs; k++) {
			// The destination start for data will be the same in all cases.
			int32_t *dest = &p_buffer[from_buf * (cs * 2) + (k * 2)];

#ifdef DEBUG_ENABLED
			if (!debug_mute && master->channels[k].active) {
#else
			if (master->channels[k].active) {
#endif // DEBUG_ENABLED
				const AudioFrame *buf = master->channels[k].buffer.ptr();

				for (int j = 0; j < to_copy; j++) {
					float l = CLAMP(buf[from + j].left, -1.0, 1.0);
					int32_t vl = l * ((1 << 20) - 1);
					int32_t vl2 = (vl < 0 ? -1 : 1) * (Math::abs(vl) << 11);
					*dest = vl2;
					dest++;

					float r = CLAMP(buf[from + j].right, -1.0, 1.0);
					int32_t vr = r * ((1 << 20) - 1);
					int32_t vr2 = (vr < 0 ? -1 : 1) * (Math::abs(vr) << 11);
					*dest = vr2;
					dest += stride_minus_one;
				}

			} else {
				// Bizarrely, profiling indicates that detecting the common case of cs == 1,
				// k == 0, and using memset is SLOWER than setting them individually.
				// Perhaps it gets optimized to a faster instruction than memset.
				for (int j = 0; j < to_copy; j++) {
					*dest = 0;
					dest++;
					*dest = 0;
					dest += stride_minus_one;
				}
			}
		}

		todo -= to_copy;
		to_mix -= to_copy;
	}

#ifdef DEBUG_ENABLED
	prof_time.add(OS::get_singleton()->get_ticks_usec() - prof_ticks);
#endif
}

void AudioServer::_mix_step() {
	bool solo_mode = false;

	// Indices first: the solo chain below looks up the buses a bus sends to.
	for (int i = 0; i < buses.size(); i++) {
		buses[i]->index_cache = i; //might be moved around by editor, so..
	}

	for (int i = 0; i < buses.size(); i++) {
		Bus *bus = buses[i];
		for (int k = 0; k < bus->channels.size(); k++) {
			bus->channels.write[k].used = false;
		}

		if (bus->solo) {
			//solo chain
			solo_mode = true;
			bus->soloed = true;
			do {
				if (bus != buses[0]) {
					//everything has a send save for master bus
					if (!bus_map.has(bus->send)) {
						bus = buses[0]; //send to master
					} else {
						int prev_index_cache = bus->index_cache;
						bus = bus_map[bus->send];
						if (bus->index_cache >= prev_index_cache) { //invalid, send to master
							bus = buses[0];
						}
					}

					bus->soloed = true;
				} else {
					bus = nullptr;
				}

			} while (bus);
		} else {
			bus->soloed = false;
		}
	}
	if (reverb_native_used) {
		_update_reverb_bus_gains(solo_mode);
	}

	// This is legacy code from 3.x that allows video players and other audio sources that do not implement AudioStreamPlayback to output audio.
	for (CallbackItem *ci : mix_callback_list) {
		ci->callback(ci->userdata);
	}

	// Main mixing loop for audio streams.
	// The basic idea here is to copy the samples returned by the AudioStreamPlayback's mix function into the audio buffers,
	//  while always maintaining a lookahead buffer of size AuSC::LOOKAHEAD_BUFFER_SIZE to allow fade-outs for sudden stoppages.
	for (AudioStreamPlaybackListNode *playback : playback_list) {
		// Paused streams are no-ops. Don't even mix audio from the stream playback.
		if (playback->state.load() == AudioStreamPlaybackListNode::PAUSED) {
			continue;
		}

		if (playback->stream_playback->get_is_sample()) {
			continue;
		}

		// If `fading_out` is true, we're in the process of fading out the stream playback.
		// TODO: Currently this sets the volume of the stream to 0 which creates a linear interpolation between its previous volume and silence.
		//  A more punchy option for fading out could be to just use the lookahead buffer.
		bool fading_out = playback->state.load() == AudioStreamPlaybackListNode::FADE_OUT_TO_DELETION || playback->state.load() == AudioStreamPlaybackListNode::FADE_OUT_TO_PAUSE;

		AudioFrame *buf = mix_buffer.ptrw();

		// Copy the old contents of the lookahead buffer into the beginning of the mix buffer.
		for (int i = 0; i < AuSC::LOOKAHEAD_BUFFER_SIZE; i++) {
			buf[i] = playback->lookahead[i];
		}

		// Mix the audio stream.
		unsigned int mixed_frames = playback->stream_playback->mix(&buf[AuSC::LOOKAHEAD_BUFFER_SIZE], playback->pitch_scale.get(), buffer_size);

		if (tag_used_audio_streams && playback->stream_playback->is_playing()) {
			playback->stream_playback->tag_used_streams();
		}

		// Check to see if the stream has run out of samples.
		if (mixed_frames != buffer_size) {
			// We know we have at least the size of our lookahead buffer for fade-out purposes.

			float fadeout_base = 0.94;
			float fadeout_coefficient = 1;
			static_assert(AuSC::LOOKAHEAD_BUFFER_SIZE == 64, "Update fadeout_base and comment here if you change AuSC::LOOKAHEAD_BUFFER_SIZE.");
			// 0.94 ^ 64 = 0.01906. There might still be a pop but it'll be way better than if we didn't do this.
			for (unsigned int idx = mixed_frames; idx < buffer_size; idx++) {
				fadeout_coefficient *= fadeout_base;
				buf[idx] *= fadeout_coefficient;
			}
			AudioStreamPlaybackListNode::PlaybackState new_state;
			new_state = AudioStreamPlaybackListNode::AWAITING_DELETION;
			playback->state.store(new_state);
		} else {
			// Move the last little bit of what we just mixed into our lookahead buffer for the next call to _mix_step.
			for (int i = 0; i < AuSC::LOOKAHEAD_BUFFER_SIZE; i++) {
				playback->lookahead[i] = buf[buffer_size + i];
			}
		}

		// HRTF panning: a voice that has it on replaces its stereo signal with the two ears' filtered signals (the
		// volumes then only scale it). It only exists on stereo output; a voice that is not on costs a copy at most.
		if (channel_count == 1) {
			AudioHRTFSet *hrtf = hrtf_set.load();
			if (hrtf) {
				const bool hrtf_on = playback->hrtf_enabled.is_set() && !fading_out;
				const Vector3 direction(playback->hrtf_direction_x.get(), playback->hrtf_direction_y.get(), playback->hrtf_direction_z.get());
				playback->hrtf_voice.set_target(*hrtf, direction, (AuSE::HRTFQuality)hrtf_quality.get(), hrtf_on);
				playback->hrtf_voice.process(buf, buf, buffer_size);
			}
		}

		// Early reflections: echoes of the sound as it is before occlusion (which is the straight line's alone), into the
		// sound's bus.
		if (playback->reflection_line) {
			const AudioReflections::Taps silent;
			const AudioReflections::Taps &target = fading_out ? silent : playback->reflection_taps;
			AudioFrame *outputs[AudioReflections::CHANNEL_PAIRS] = {};
			int outputs_count = 0;
			if (!target.is_silent() || playback->reflection_line->is_sounding()) {
				const int bus_idx = thread_find_bus_index(playback->reflection_bus);
				outputs_count = MIN(channel_count, AudioReflections::CHANNEL_PAIRS);
				for (int c = 0; c < outputs_count; c++) {
					outputs[c] = thread_get_channel_mix_buffer(bus_idx, c);
				}
			}
			playback->reflection_line->process(buf, buffer_size, target, outputs_count, outputs);
		}

		// Dynamic occlusion: the gain and low-pass the tracer measured for this sound. A sound that takes no part
		// (cutoff 0) costs nothing, until it has once, and then keeps its settled filter.
		{
			const float occlusion_cutoff = playback->occlusion_cutoff_hz.get();
			if (occlusion_cutoff > 0.0f || playback->occlusion_filter.is_active()) {
				playback->occlusion_filter.process(buf, buffer_size, playback->occlusion_gain.get(), occlusion_cutoff, get_mix_rate(), playback->occlusion_low_gain.get());
			}
		}

		// Path-traced reverb: the mono mix of this sound, after HRTF and occlusion and before the volumes (so without
		// the distance), times its send, goes to the reverb's input. The sound's bus scales it (mute, solo, volume).
		{
			// Its zone's mix gets the send, the others' fade out of this sound (a sound that moves to another room).
			const float send = fading_out ? 0.0f : playback->reverb_send.get();
			const float listener_send = fading_out ? 0.0f : playback->reverb_listener_send.get();
			if (send > 0.0f || listener_send > 0.0f || playback->reverb_send_state.is_active()) {
				const float bus_gain = buses[thread_find_bus_index(playback->reverb_source_bus)]->reverb_gain;
				playback->reverb_send_state.process(buf, buffer_size, send, CLAMP(playback->reverb_zone.get(), 0, AudioReverb::MAX_ZONES - 1), listener_send, [&](int p_zone) {
					if (!reverb_mix_dirty[p_zone]) {
						for (uint32_t i = 0; i < buffer_size; i++) {
							reverb_mix[p_zone][i] = 0.0f;
						}
						reverb_mix_dirty[p_zone] = true;
					}
					return reverb_mix[p_zone].ptr(); }, bus_gain);
			}
		}

		// Get the bus details for this playback. This contains information about which buses the playback is assigned to and the volume of the playback on each bus.
		AudioStreamPlaybackBusDetails *bus_details_ptr = playback->bus_details.load();
		ERR_FAIL_NULL(bus_details_ptr);
		// Make a copy of the bus details so we can modify it without worrying about other threads.
		AudioStreamPlaybackBusDetails bus_details = *bus_details_ptr;

		// Mix to any active buses.
		for (int idx = 0; idx < AuSC::MAX_BUSES_PER_PLAYBACK; idx++) {
			if (!bus_details.bus_active[idx]) {
				continue;
			}
			// This is the AudioServer-internal index of the bus we're mixing to in this step of the loop. Not to be confused with `idx` which is an index into `AudioStreamPlaybackBusDetails` member var arrays.
			int bus_idx = thread_find_bus_index(bus_details.bus[idx]);

			// It's important to know whether or not this bus was active in the previous mix step of this stream. If it was, we need to perform volume interpolation to avoid pops.
			int prev_bus_idx = -1;
			for (int search_idx = 0; search_idx < AuSC::MAX_BUSES_PER_PLAYBACK; search_idx++) {
				if (!playback->prev_bus_details->bus_active[search_idx]) {
					continue;
				}
				// If the StringNames of the buses match, we've found the previous bus index. This indicates that this playback mixed to `prev_bus_details->bus[prev_bus_index]` in the previous mix step, which gives us a way to look up the playback's previous volume.
				if (playback->prev_bus_details->bus[search_idx].hash() == bus_details.bus[idx].hash()) {
					prev_bus_idx = search_idx;
					break;
				}
			}

			// It's now time to mix to the bus. We do this by going through each channel of the bus and mixing to it.
			//  The channels correspond to output channels of the audio device, e.g. stereo or 5.1. To reduce needless nesting, this is done with a helper method named `_mix_step_for_channel`.
			for (int channel_idx = 0; channel_idx < channel_count; channel_idx++) {
				AudioFrame *channel_buf = thread_get_channel_mix_buffer(bus_idx, channel_idx);
				// TODO: This `fading_out` check could be replaced with with an exponential fadeout of the samples from the lookahead buffer for more punchy results.
				if (fading_out) {
					bus_details.volume[idx][channel_idx] = AudioFrame(0, 0);
				}
				AudioFrame channel_vol = bus_details.volume[idx][channel_idx];

				// If this bus was not active in the previous mix step, we want to start playback at the full volume to avoid crushing transients.
				AudioFrame prev_channel_vol = channel_vol;
				// If this bus was active in the previous mix step, we need to interpolate between the previous volume and the current volume to avoid pops. Set `prev_channel_volume` accordingly.
				if (prev_bus_idx != -1) {
					prev_channel_vol = playback->prev_bus_details->volume[prev_bus_idx][channel_idx];
				}
				_mix_step_for_channel(channel_buf, buf, prev_channel_vol, channel_vol, playback->attenuation_filter_cutoff_hz.get(), playback->highshelf_gain.get(), &playback->filter_process[channel_idx * 2], &playback->filter_process[channel_idx * 2 + 1]);
			}
		}

		// Now go through and fade-out any buses that were being played to previously that we missed by going through current data.
		for (int idx = 0; idx < AuSC::MAX_BUSES_PER_PLAYBACK; idx++) {
			if (!playback->prev_bus_details->bus_active[idx]) {
				continue;
			}
			int bus_idx = thread_find_bus_index(playback->prev_bus_details->bus[idx]);

			int current_bus_idx = -1;
			for (int search_idx = 0; search_idx < AuSC::MAX_BUSES_PER_PLAYBACK; search_idx++) {
				if (bus_details.bus[search_idx] == playback->prev_bus_details->bus[idx]) {
					current_bus_idx = search_idx;
				}
			}
			if (current_bus_idx != -1) {
				// If we found a corresponding bus in the current bus assignments, we've already mixed to this bus.
				continue;
			}

			for (int channel_idx = 0; channel_idx < channel_count; channel_idx++) {
				AudioFrame *channel_buf = thread_get_channel_mix_buffer(bus_idx, channel_idx);
				AudioFrame prev_channel_vol = playback->prev_bus_details->volume[idx][channel_idx];
				// Fade out to silence. This could be replaced with an exponential fadeout of the samples from the lookahead buffer for more punchy results.
				_mix_step_for_channel(channel_buf, buf, prev_channel_vol, AudioFrame(0, 0), playback->attenuation_filter_cutoff_hz.get(), playback->highshelf_gain.get(), &playback->filter_process[channel_idx * 2], &playback->filter_process[channel_idx * 2 + 1]);
			}
		}

		// Copy the bus details we mixed with to the previous bus details to maintain volume ramps.
		for (int i = 0; i < AuSC::MAX_BUSES_PER_PLAYBACK; i++) {
			playback->prev_bus_details->bus_active[i] = bus_details.bus_active[i];
		}
		for (int i = 0; i < AuSC::MAX_BUSES_PER_PLAYBACK; i++) {
			playback->prev_bus_details->bus[i] = bus_details.bus[i];
		}
		for (int i = 0; i < AuSC::MAX_BUSES_PER_PLAYBACK; i++) {
			for (int j = 0; j < AuSC::MAX_CHANNELS_PER_BUS; j++) {
				playback->prev_bus_details->volume[i][j] = bus_details.volume[i][j];
			}
		}

		switch (playback->state.load()) {
			case AudioStreamPlaybackListNode::AWAITING_DELETION:
			case AudioStreamPlaybackListNode::FADE_OUT_TO_DELETION:
				// Remove the playback from the list.
				_delete_stream_playback_list_node(playback);
				break;
			case AudioStreamPlaybackListNode::FADE_OUT_TO_PAUSE: {
				// Pause the stream.
				playback->state.store(AudioStreamPlaybackListNode::PAUSED);
			} break;
			case AudioStreamPlaybackListNode::PLAYING:
			case AudioStreamPlaybackListNode::PAUSED:
				// No-op!
				break;
		}
	}

	// The reverb: the sum of the sends, convolved with the room's impulse response, goes to the reverb bus (Master unless
	// the game chose another), so that bus's effects and volume apply to it. It runs for as long as the impulse response
	// rings after the last send has stopped.
	// One convolver per zone; they all add to the same bus.
	for (int zone = 0; zone < AudioReverb::MAX_ZONES; zone++) {
		if (reverb_pending[zone].is_valid()) {
			reverb_convolver[zone].set_impulse(reverb_pending[zone], (int)get_mix_rate());
			reverb_pending[zone].unref();
		}
		if (reverb_mix_dirty[zone] || !reverb_convolver[zone].is_idle()) {
			if (!reverb_mix_dirty[zone]) {
				for (uint32_t i = 0; i < buffer_size; i++) {
					reverb_mix[zone][i] = 0.0f;
				}
			}
			AudioFrame *reverb_target = thread_get_channel_mix_buffer(thread_find_bus_index(reverb_bus), 0);
			if (reverb_target) {
				reverb_convolver[zone].process(reverb_mix[zone].ptr(), reverb_target, buffer_size, Math::db_to_linear(reverb_level_db.get()));
			}
			reverb_mix_dirty[zone] = false;
		}
	}

	// Now that all of the buses have their audio sources mixed into them, we can process the effects and bus sends.
	for (int i = buses.size() - 1; i >= 0; i--) {
		Bus *bus = buses[i];

		for (int k = 0; k < bus->channels.size(); k++) {
			if (bus->channels[k].active && !bus->channels[k].used) {
				// Buffer was not used, but it's still active, so it must be cleaned.
				AudioFrame *buf = bus->channels.write[k].buffer.ptrw();

				for (uint32_t j = 0; j < buffer_size; j++) {
					buf[j] = AudioFrame(0, 0);
				}
			}
		}

		// Process effects.
		if (!bus->bypass) {
			for (int j = 0; j < bus->effects.size(); j++) {
				if (!bus->effects[j].enabled) {
					continue;
				}

#ifdef DEBUG_ENABLED
				uint64_t ticks = OS::get_singleton()->get_ticks_usec();
#endif

				for (int k = 0; k < bus->channels.size(); k++) {
					if (!(bus->channels[k].active || bus->channels[k].effect_instances[j]->process_silence())) {
						continue;
					}
					bus->channels.write[k].effect_instances.write[j]->process(bus->channels[k].buffer.ptr(), temp_buffer.write[k].ptrw(), buffer_size);
				}

				// Swap buffers, so internal buffer always has the right data.
				for (int k = 0; k < bus->channels.size(); k++) {
					if (!(buses[i]->channels[k].active || bus->channels[k].effect_instances[j]->process_silence())) {
						continue;
					}
					SWAP(bus->channels.write[k].buffer, temp_buffer.write[k]);
				}

#ifdef DEBUG_ENABLED
				bus->effects.write[j].prof_time += OS::get_singleton()->get_ticks_usec() - ticks;
#endif
			}
		}

		// Process send.

		Bus *send = nullptr;

		if (i > 0) {
			// Everything has a send except for the master bus.
			if (!bus_map.has(bus->send)) {
				send = buses[0];
			} else {
				send = bus_map[bus->send];
				if (send->index_cache >= bus->index_cache) { // Invalid, send to master.
					send = buses[0];
				}
			}
		}

		for (int k = 0; k < bus->channels.size(); k++) {
			if (!bus->channels[k].active) {
				bus->channels.write[k].peak_volume = AudioFrame(AuSC::AUDIO_MIN_PEAK_DB, AuSC::AUDIO_MIN_PEAK_DB);
				continue;
			}

			AudioFrame *buf = bus->channels.write[k].buffer.ptrw();

			AudioFrame peak = AudioFrame(0, 0);

			float volume = Math::db_to_linear(bus->volume_db);

			if (solo_mode) {
				if (!bus->soloed) {
					volume = 0.0;
				}
			} else {
				if (bus->mute) {
					volume = 0.0;
				}
			}

			// Apply volume and compute peak.
			for (uint32_t j = 0; j < buffer_size; j++) {
				buf[j] *= volume;

				float l = Math::abs(buf[j].left);
				if (l > peak.left) {
					peak.left = l;
				}
				float r = Math::abs(buf[j].right);
				if (r > peak.right) {
					peak.right = r;
				}
			}

			bus->channels.write[k].peak_volume = AudioFrame(Math::linear_to_db(peak.left + AuSC::AUDIO_PEAK_OFFSET), Math::linear_to_db(peak.right + AuSC::AUDIO_PEAK_OFFSET));

			if (!bus->channels[k].used) {
				// See if any audio is contained, because channel was not used.

				if (MAX(peak.right, peak.left) > Math::db_to_linear(channel_disable_threshold_db)) {
					bus->channels.write[k].last_mix_with_audio = mix_frames;
				} else if (mix_frames - bus->channels[k].last_mix_with_audio > channel_disable_frames) {
					bus->channels.write[k].active = false;
					continue; //went inactive, don't mix.
				}
			}

			if (send) {
				// If not master bus, send.
				AudioFrame *target_buf = thread_get_channel_mix_buffer(send->index_cache, k);

				for (uint32_t j = 0; j < buffer_size; j++) {
					target_buf[j] += buf[j];
				}
			}
		}
	}

	mix_frames += buffer_size;
	to_mix = buffer_size;
}

void AudioServer::_mix_step_for_channel(AudioFrame *p_out_buf, AudioFrame *p_source_buf, AudioFrame p_vol_start, AudioFrame p_vol_final, float p_attenuation_filter_cutoff_hz, float p_highshelf_gain, AudioFilterSW::Processor *p_processor_l, AudioFilterSW::Processor *p_processor_r) {
	// TODO: In the future it could be nice to replace all of these hardcoded effects with something a bit cleaner and more flexible, but for now this is what we do to support 3D audio players.
	if (p_highshelf_gain != 0) {
		AudioFilterSW filter;
		filter.set_mode(AudioFilterSW::HIGHSHELF);
		filter.set_sampling_rate(AudioServer::get_singleton()->get_mix_rate());
		filter.set_cutoff(p_attenuation_filter_cutoff_hz);
		filter.set_resonance(1);
		filter.set_stages(1);
		filter.set_gain(p_highshelf_gain);

		ERR_FAIL_NULL(p_processor_l);
		ERR_FAIL_NULL(p_processor_r);

		bool is_just_started = p_vol_start.left == 0 && p_vol_start.right == 0;
		p_processor_l->set_filter(&filter, /* clear_history= */ is_just_started);
		p_processor_l->update_coeffs(buffer_size);
		p_processor_r->set_filter(&filter, /* clear_history= */ is_just_started);
		p_processor_r->update_coeffs(buffer_size);

		for (unsigned int frame_idx = 0; frame_idx < buffer_size; frame_idx++) {
			// TODO: Make lerp speed buffer-size-invariant if buffer_size ever becomes a project setting to avoid very small buffer sizes causing pops due to too-fast lerps.
			float lerp_param = (float)frame_idx / buffer_size;
			AudioFrame vol = p_vol_final * lerp_param + (1 - lerp_param) * p_vol_start;
			AudioFrame mixed = vol * p_source_buf[frame_idx];
			p_processor_l->process_one_interp(mixed.left);
			p_processor_r->process_one_interp(mixed.right);
			p_out_buf[frame_idx] += mixed;
		}

	} else {
		for (unsigned int frame_idx = 0; frame_idx < buffer_size; frame_idx++) {
			// TODO: Make lerp speed buffer-size-invariant if buffer_size ever becomes a project setting to avoid very small buffer sizes causing pops due to too-fast lerps.
			float lerp_param = (float)frame_idx / buffer_size;
			p_out_buf[frame_idx] += (p_vol_final * lerp_param + (1 - lerp_param) * p_vol_start) * p_source_buf[frame_idx];
		}
	}
}

AudioServer::AudioStreamPlaybackListNode *AudioServer::_find_playback_list_node(Ref<AudioStreamPlayback> p_playback) {
	for (AudioStreamPlaybackListNode *playback_list_node : playback_list) {
		if (playback_list_node->stream_playback == p_playback) {
			return playback_list_node;
		}
	}
	return nullptr;
}

void AudioServer::_delete_stream_playback(Ref<AudioStreamPlayback> p_playback) {
	ERR_FAIL_COND(p_playback.is_null());
	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (playback_node) {
		_delete_stream_playback_list_node(playback_node);
	}
}

void AudioServer::_set_output_driver_sleep(bool p_enable) {
	AudioDriver *driver = AudioDriver::get_singleton();
	if (!driver) {
		return;
	}

	if (!driver->can_output_device_sleep() || output_driver_sleeping == p_enable) {
		return;
	}

	if (driver->set_output_device_sleep(p_enable)) {
		output_driver_sleeping = p_enable;
	}
}

void AudioServer::_delete_stream_playback_list_node(AudioStreamPlaybackListNode *p_playback_node) {
	if (!p_playback_node->removed_from_playback_list.set_if_clear()) {
		return;
	}

	int32_t previous_stream_count = playback_stream_count.postdecrement();
	if (previous_stream_count <= 0) {
		playback_stream_count.set(0);
		ERR_PRINT("AudioServer playback stream counter underflowed.");
	}

	// Remove the playback from the list, registering a destructor to be run on the main thread.
	playback_list.erase(p_playback_node, [](AudioStreamPlaybackListNode *p) {
		delete p->prev_bus_details;
		delete p->bus_details.load();
		if (p->reflection_line) {
			memdelete(p->reflection_line);
		}
		p->stream_playback.unref();
		delete p;
	});
}

bool AudioServer::thread_has_channel_mix_buffer(int p_bus, int p_buffer) const {
	if (p_bus < 0 || p_bus >= buses.size()) {
		return false;
	}
	if (p_buffer < 0 || p_buffer >= buses[p_bus]->channels.size()) {
		return false;
	}
	return true;
}

AudioFrame *AudioServer::thread_get_channel_mix_buffer(int p_bus, int p_buffer) {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), nullptr);
	ERR_FAIL_INDEX_V(p_buffer, buses[p_bus]->channels.size(), nullptr);

	AudioFrame *data = buses.write[p_bus]->channels.write[p_buffer].buffer.ptrw();

	if (!buses[p_bus]->channels[p_buffer].used) {
		buses.write[p_bus]->channels.write[p_buffer].used = true;
		buses.write[p_bus]->channels.write[p_buffer].active = true;
		buses.write[p_bus]->channels.write[p_buffer].last_mix_with_audio = mix_frames;
		for (uint32_t i = 0; i < buffer_size; i++) {
			data[i] = AudioFrame(0, 0);
		}
	}

	return data;
}

int AudioServer::thread_get_mix_buffer_size() const {
	return buffer_size;
}

int AudioServer::_get_bus_send_index(int p_bus) const {
	const HashMap<StringName, Bus *>::ConstIterator E = bus_map.find(buses[p_bus]->send);
	if (!E || E->value->index_cache >= p_bus) {
		return 0;
	}
	return E->value->index_cache;
}

void AudioServer::_update_reverb_bus_gains(bool p_solo_mode) {
	// The buses the wet signal goes through, from the reverb bus down to Master, apply their own volume and mute to it
	// there, so a sound's send stops at the first of them: a slider must not count twice.
	for (Bus *bus : buses) {
		bus->reverb_gain = -1.0f;
	}
	for (int i = thread_find_bus_index(reverb_bus); i > 0; i = _get_bus_send_index(i)) {
		buses[i]->reverb_gain = 1.0f;
	}
	buses[0]->reverb_gain = 1.0f;
	// A bus sends to one before it, so one pass in order has every send's gain ready.
	for (int i = 1; i < buses.size(); i++) {
		Bus *bus = buses[i];
		if (bus->reverb_gain >= 0.0f) {
			continue;
		}
		const bool audible = p_solo_mode ? bus->soloed : !bus->mute;
		bus->reverb_gain = audible ? Math::db_to_linear(bus->volume_db) * buses[_get_bus_send_index(i)]->reverb_gain : 0.0f;
	}
}

int AudioServer::thread_find_bus_index(const StringName &p_name) {
	if (bus_map.has(p_name)) {
		return bus_map[p_name]->index_cache;
	} else {
		return 0;
	}
}

#ifdef DEBUG_ENABLED
void AudioServer::set_debug_mute(bool p_mute) {
	debug_mute = p_mute;
}

bool AudioServer::get_debug_mute() const {
	return debug_mute;
}
#endif // DEBUG_ENABLED

void AudioServer::set_bus_count(int p_count) {
	sample_effects_clean_buses.clear();
	ERR_FAIL_COND(p_count < 1);
	ERR_FAIL_INDEX(p_count, 256);

	MARK_EDITED

	lock();
	int cb = buses.size();

	if (p_count < buses.size()) {
		for (int i = p_count; i < buses.size(); i++) {
			bus_map.erase(buses[i]->name);
			memdelete(buses[i]);
		}
	}

	buses.resize(p_count);

	for (int i = cb; i < buses.size(); i++) {
		String attempt = "New Bus";
		int attempts = 1;
		while (true) {
			bool name_free = true;
			for (int j = 0; j < i; j++) {
				if (buses[j]->name == attempt) {
					name_free = false;
					break;
				}
			}

			if (!name_free) {
				attempts++;
				attempt = "New Bus " + itos(attempts);
			} else {
				break;
			}
		}

		buses.write[i] = memnew(Bus);
		buses.write[i]->channels.resize(channel_count);
		for (int j = 0; j < channel_count; j++) {
			buses.write[i]->channels.write[j].buffer.resize(buffer_size);
		}
		buses[i]->name = attempt;
		buses[i]->solo = false;
		buses[i]->mute = false;
		buses[i]->bypass = false;
		buses[i]->volume_db = 0;
		if (i > 0) {
			buses[i]->send = SceneStringName(Master);
		}

		bus_map[attempt] = buses[i];
	}

	unlock();

	AudioDriver::get_singleton()->set_sample_bus_count(p_count);
	_update_sample_reverb_bus();

	emit_signal(SNAME("bus_layout_changed"));
}

void AudioServer::remove_bus(int p_index) {
	sample_effects_clean_buses.clear();
	ERR_FAIL_INDEX(p_index, buses.size());
	ERR_FAIL_COND(p_index == 0);

	MARK_EDITED

	lock();
	bus_map.erase(buses[p_index]->name);
	memdelete(buses[p_index]);
	buses.remove_at(p_index);
	unlock();

	AudioDriver::get_singleton()->remove_sample_bus(p_index);
	_update_sample_reverb_bus();

	emit_signal(SNAME("bus_layout_changed"));
}

void AudioServer::add_bus(int p_at_pos) {
	sample_effects_clean_buses.clear();
	MARK_EDITED

	if (p_at_pos >= buses.size()) {
		p_at_pos = -1;
	} else if (p_at_pos == 0) {
		if (buses.size() > 1) {
			p_at_pos = 1;
		} else {
			p_at_pos = -1;
		}
	}

	String attempt = "New Bus";
	int attempts = 1;
	while (true) {
		bool name_free = true;
		for (int j = 0; j < buses.size(); j++) {
			if (buses[j]->name == attempt) {
				name_free = false;
				break;
			}
		}

		if (!name_free) {
			attempts++;
			attempt = "New Bus " + itos(attempts);
		} else {
			break;
		}
	}

	Bus *bus = memnew(Bus);
	bus->channels.resize(channel_count);
	for (int j = 0; j < channel_count; j++) {
		bus->channels.write[j].buffer.resize(buffer_size);
	}
	bus->name = attempt;
	bus->solo = false;
	bus->mute = false;
	bus->bypass = false;
	bus->volume_db = 0;

	bus_map[attempt] = bus;

	if (p_at_pos == -1) {
		p_at_pos = buses.size();
		buses.push_back(bus);
	} else {
		buses.insert(p_at_pos, bus);
	}

	AudioDriver::get_singleton()->add_sample_bus(p_at_pos);
	_update_sample_reverb_bus();

	emit_signal(SNAME("bus_layout_changed"));
}

void AudioServer::move_bus(int p_bus, int p_to_pos) {
	sample_effects_clean_buses.clear();
	ERR_FAIL_COND(p_bus < 1 || p_bus >= buses.size());
	ERR_FAIL_COND(p_to_pos != -1 && (p_to_pos < 1 || p_to_pos > buses.size()));

	MARK_EDITED

	if (p_bus == p_to_pos) {
		return;
	}

	Bus *bus = buses[p_bus];
	buses.remove_at(p_bus);

	if (p_to_pos == -1) {
		buses.push_back(bus);
	} else if (p_to_pos < p_bus) {
		buses.insert(p_to_pos, bus);
	} else {
		buses.insert(p_to_pos - 1, bus);
	}

	AudioDriver::get_singleton()->move_sample_bus(p_bus, p_to_pos);
	_update_sample_reverb_bus();

	emit_signal(SNAME("bus_layout_changed"));
}

int AudioServer::get_bus_count() const {
	return buses.size();
}

void AudioServer::set_bus_name(int p_bus, const String &p_name) {
	sample_effects_clean_buses.clear();
	ERR_FAIL_INDEX(p_bus, buses.size());
	if (p_bus == 0 && p_name != "Master") {
		return; // Bus 0 is always "Master".
	}

	MARK_EDITED

	lock();

	StringName old_name = buses[p_bus]->name;

	if (old_name == p_name) {
		unlock();
		return;
	}

	String attempt = p_name;
	int attempts = 1;

	while (true) {
		bool name_free = true;
		for (int i = 0; i < buses.size(); i++) {
			if (buses[i]->name == attempt) {
				name_free = false;
				break;
			}
		}

		if (name_free) {
			break;
		}

		attempts++;
		attempt = p_name + " " + itos(attempts);
	}
	bus_map.erase(old_name);
	buses[p_bus]->name = attempt;
	bus_map[attempt] = buses[p_bus];
	unlock();

	_update_sample_reverb_bus();
	emit_signal(SNAME("bus_renamed"), p_bus, old_name, attempt);
}

String AudioServer::get_bus_name(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), String());
	return buses[p_bus]->name;
}

int AudioServer::get_bus_index(const StringName &p_bus_name) const {
	for (int i = 0; i < buses.size(); ++i) {
		if (buses[i]->name == p_bus_name) {
			return i;
		}
	}
	return -1;
}

void AudioServer::set_bus_volume_db(int p_bus, float p_volume_db) {
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	buses[p_bus]->volume_db = p_volume_db;

	AudioDriver::get_singleton()->set_sample_bus_volume_db(p_bus, p_volume_db);
}

float AudioServer::get_bus_volume_db(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), 0);
	return buses[p_bus]->volume_db;
}

void AudioServer::set_bus_volume_linear(int p_bus, float p_volume_linear) {
	set_bus_volume_db(p_bus, Math::linear_to_db(p_volume_linear));
}

float AudioServer::get_bus_volume_linear(int p_bus) const {
	return Math::db_to_linear(get_bus_volume_db(p_bus));
}

int AudioServer::get_bus_channels(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), 0);
	return buses[p_bus]->channels.size();
}

void AudioServer::set_bus_send(int p_bus, const StringName &p_send) {
	sample_effects_clean_buses.clear();
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	buses[p_bus]->send = p_send;

	AudioDriver::get_singleton()->set_sample_bus_send(p_bus, p_send);
}

StringName AudioServer::get_bus_send(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), StringName());
	return buses[p_bus]->send;
}

void AudioServer::set_bus_solo(int p_bus, bool p_enable) {
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	buses[p_bus]->solo = p_enable;

	AudioDriver::get_singleton()->set_sample_bus_solo(p_bus, p_enable);
}

bool AudioServer::is_bus_solo(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), false);

	return buses[p_bus]->solo;
}

void AudioServer::set_bus_mute(int p_bus, bool p_enable) {
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	buses[p_bus]->mute = p_enable;

	AudioDriver::get_singleton()->set_sample_bus_mute(p_bus, p_enable);
}

bool AudioServer::is_bus_mute(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), false);

	return buses[p_bus]->mute;
}

void AudioServer::set_bus_bypass_effects(int p_bus, bool p_enable) {
	sample_effects_clean_buses.clear();
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	buses[p_bus]->bypass = p_enable;
}

bool AudioServer::is_bus_bypassing_effects(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), false);

	return buses[p_bus]->bypass;
}

void AudioServer::_update_bus_effects(int p_bus) {
	for (int i = 0; i < buses[p_bus]->channels.size(); i++) {
		buses.write[p_bus]->channels.write[i].effect_instances.resize(buses[p_bus]->effects.size());
		for (int j = 0; j < buses[p_bus]->effects.size(); j++) {
			Ref<AudioEffectInstance> fx = buses.write[p_bus]->effects.write[j].effect->instantiate();
			if (Object::cast_to<AudioEffectCompressorInstance>(*fx)) {
				Object::cast_to<AudioEffectCompressorInstance>(*fx)->set_current_channel(i);
			}
			buses.write[p_bus]->channels.write[i].effect_instances.write[j] = fx;
		}
	}
}

void AudioServer::add_bus_effect(int p_bus, const Ref<AudioEffect> &p_effect, int p_at_pos) {
	sample_effects_clean_buses.clear();
	ERR_FAIL_COND(p_effect.is_null());
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	lock();

	Bus::Effect fx;
	fx.effect = p_effect;
	//fx.instance=p_effect->instantiate();
	fx.enabled = true;
#ifdef DEBUG_ENABLED
	fx.prof_time = 0;
#endif

	if (p_at_pos >= buses[p_bus]->effects.size() || p_at_pos < 0) {
		buses[p_bus]->effects.push_back(fx);
	} else {
		buses[p_bus]->effects.insert(p_at_pos, fx);
	}

	_update_bus_effects(p_bus);

	unlock();
}

void AudioServer::remove_bus_effect(int p_bus, int p_effect) {
	sample_effects_clean_buses.clear();
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	lock();

	buses[p_bus]->effects.remove_at(p_effect);
	_update_bus_effects(p_bus);

	unlock();
}

int AudioServer::get_bus_effect_count(int p_bus) {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), 0);

	return buses[p_bus]->effects.size();
}

Ref<AudioEffectInstance> AudioServer::get_bus_effect_instance(int p_bus, int p_effect, int p_channel) {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), Ref<AudioEffectInstance>());
	ERR_FAIL_INDEX_V(p_effect, buses[p_bus]->effects.size(), Ref<AudioEffectInstance>());
	ERR_FAIL_INDEX_V(p_channel, buses[p_bus]->channels.size(), Ref<AudioEffectInstance>());

	return buses[p_bus]->channels[p_channel].effect_instances[p_effect];
}

Ref<AudioEffect> AudioServer::get_bus_effect(int p_bus, int p_effect) {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), Ref<AudioEffect>());
	ERR_FAIL_INDEX_V(p_effect, buses[p_bus]->effects.size(), Ref<AudioEffect>());

	return buses[p_bus]->effects[p_effect].effect;
}

void AudioServer::swap_bus_effects(int p_bus, int p_effect, int p_by_effect) {
	sample_effects_clean_buses.clear();
	ERR_FAIL_INDEX(p_bus, buses.size());
	ERR_FAIL_INDEX(p_effect, buses[p_bus]->effects.size());
	ERR_FAIL_INDEX(p_by_effect, buses[p_bus]->effects.size());

	MARK_EDITED

	lock();
	SWAP(buses.write[p_bus]->effects.write[p_effect], buses.write[p_bus]->effects.write[p_by_effect]);
	_update_bus_effects(p_bus);
	unlock();
}

void AudioServer::set_bus_effect_enabled(int p_bus, int p_effect, bool p_enabled) {
	sample_effects_clean_buses.clear();
	ERR_FAIL_INDEX(p_bus, buses.size());
	ERR_FAIL_INDEX(p_effect, buses[p_bus]->effects.size());

	MARK_EDITED

	buses.write[p_bus]->effects.write[p_effect].enabled = p_enabled;
}

bool AudioServer::is_bus_effect_enabled(int p_bus, int p_effect) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), false);
	ERR_FAIL_INDEX_V(p_effect, buses[p_bus]->effects.size(), false);
	return buses[p_bus]->effects[p_effect].enabled;
}

float AudioServer::get_bus_peak_volume_left_db(int p_bus, int p_channel) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), 0);
	ERR_FAIL_INDEX_V(p_channel, buses[p_bus]->channels.size(), 0);

	return buses[p_bus]->channels[p_channel].peak_volume.left;
}

float AudioServer::get_bus_peak_volume_right_db(int p_bus, int p_channel) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), 0);
	ERR_FAIL_INDEX_V(p_channel, buses[p_bus]->channels.size(), 0);

	return buses[p_bus]->channels[p_channel].peak_volume.right;
}

bool AudioServer::is_bus_channel_active(int p_bus, int p_channel) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), false);
	ERR_FAIL_INDEX_V(p_channel, buses[p_bus]->channels.size(), false);

	return buses[p_bus]->channels[p_channel].active;
}

void AudioServer::set_playback_speed_scale(float p_scale) {
	ERR_FAIL_COND(p_scale <= 0);

	playback_speed_scale = p_scale;
}

float AudioServer::get_playback_speed_scale() const {
	return playback_speed_scale;
}

void AudioServer::start_playback_stream(Ref<AudioStreamPlayback> p_playback, const StringName &p_bus, Vector<AudioFrame> p_volume_db_vector, float p_start_time, float p_pitch_scale, bool p_paused) {
	ERR_FAIL_COND(p_playback.is_null());

	HashMap<StringName, Vector<AudioFrame>> map;
	map[p_bus] = p_volume_db_vector;

	start_playback_stream(p_playback, map, p_start_time, p_pitch_scale, 0, 0, p_paused);
}

void AudioServer::start_playback_stream(Ref<AudioStreamPlayback> p_playback, const HashMap<StringName, Vector<AudioFrame>> &p_bus_volumes, float p_start_time, float p_pitch_scale, float p_highshelf_gain, float p_attenuation_cutoff_hz, bool p_paused) {
	ERR_FAIL_COND(p_playback.is_null());

	AudioStreamPlaybackListNode *playback_node = new AudioStreamPlaybackListNode();
	playback_node->stream_playback = p_playback;
	playback_node->stream_playback->start(p_start_time);

	AudioStreamPlaybackBusDetails *new_bus_details = new AudioStreamPlaybackBusDetails();
	int idx = 0;
	for (KeyValue<StringName, Vector<AudioFrame>> pair : p_bus_volumes) {
		if (pair.value.size() < channel_count || pair.value.size() != AuSC::MAX_CHANNELS_PER_BUS) {
			delete playback_node;
			delete new_bus_details;
			ERR_FAIL();
		}

		new_bus_details->bus_active[idx] = true;
		new_bus_details->bus[idx] = pair.key;
		for (int channel_idx = 0; channel_idx < AuSC::MAX_CHANNELS_PER_BUS; channel_idx++) {
			new_bus_details->volume[idx][channel_idx] = pair.value[channel_idx];
		}
		idx++;
	}
	playback_node->bus_details.store(new_bus_details);
	playback_node->prev_bus_details = new AudioStreamPlaybackBusDetails();

	playback_node->pitch_scale.set(p_pitch_scale);
	playback_node->highshelf_gain.set(p_highshelf_gain);
	playback_node->attenuation_filter_cutoff_hz.set(p_attenuation_cutoff_hz);

	memset(playback_node->prev_bus_details->volume, 0, sizeof(playback_node->prev_bus_details->volume));

	for (AudioFrame &frame : playback_node->lookahead) {
		frame = AudioFrame(0, 0);
	}

	playback_node->state.store(p_paused ? AudioStreamPlaybackListNode::PAUSED : AudioStreamPlaybackListNode::PLAYING);

	playback_list.insert(playback_node);
	playback_stream_count.increment();
	playback_stream_idle_since_msec = 0;
	_set_output_driver_sleep(false);
}

void AudioServer::stop_playback_stream(Ref<AudioStreamPlayback> p_playback) {
	ERR_FAIL_COND(p_playback.is_null());

	// Handle sample playback.
	if (p_playback->get_is_sample()) {
		if (p_playback->get_sample_playback().is_valid()) {
			AudioServer::get_singleton()->stop_sample_playback(p_playback->get_sample_playback());
		} else {
			_delete_stream_playback(p_playback);
		}
		return;
	}

	if (!p_playback->is_playing()) {
		p_playback->stop();
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}

	AudioStreamPlaybackListNode::PlaybackState new_state, old_state;
	do {
		old_state = playback_node->state.load();
		if (old_state == AudioStreamPlaybackListNode::AWAITING_DELETION) {
			break; // Don't fade out again.
		}
		new_state = AudioStreamPlaybackListNode::FADE_OUT_TO_DELETION;

	} while (!playback_node->state.compare_exchange_strong(old_state, new_state));
}

void AudioServer::set_playback_bus_exclusive(Ref<AudioStreamPlayback> p_playback, const StringName &p_bus, Vector<AudioFrame> p_volumes) {
	ERR_FAIL_COND(p_volumes.size() != AuSC::MAX_CHANNELS_PER_BUS);

	HashMap<StringName, Vector<AudioFrame>> map;
	map[p_bus] = p_volumes;

	set_playback_bus_volumes_linear(p_playback, map);
}

void AudioServer::set_playback_bus_volumes_linear(Ref<AudioStreamPlayback> p_playback, const HashMap<StringName, Vector<AudioFrame>> &p_bus_volumes) {
	ERR_FAIL_COND(p_bus_volumes.size() > AuSC::MAX_BUSES_PER_PLAYBACK);

	// Samples.
	if (p_playback->get_is_sample() && p_playback->get_sample_playback().is_valid()) {
		Ref<AudioSamplePlayback> sample_playback = p_playback->get_sample_playback();
		AudioDriver::get_singleton()->set_sample_playback_bus_volumes_linear(sample_playback, p_bus_volumes);
		return;
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}
	AudioStreamPlaybackBusDetails *old_bus_details, *new_bus_details = new AudioStreamPlaybackBusDetails();

	int idx = 0;
	for (KeyValue<StringName, Vector<AudioFrame>> pair : p_bus_volumes) {
		if (idx >= AuSC::MAX_BUSES_PER_PLAYBACK) {
			break;
		}
		if (pair.value.size() < channel_count || pair.value.size() != AuSC::MAX_CHANNELS_PER_BUS) {
			delete new_bus_details;
			ERR_FAIL();
		}

		new_bus_details->bus_active[idx] = true;
		new_bus_details->bus[idx] = pair.key;
		for (int channel_idx = 0; channel_idx < AuSC::MAX_CHANNELS_PER_BUS; channel_idx++) {
			new_bus_details->volume[idx][channel_idx] = pair.value[channel_idx];
		}
		idx++;
	}

	do {
		old_bus_details = playback_node->bus_details.load();
	} while (!playback_node->bus_details.compare_exchange_strong(old_bus_details, new_bus_details));

	bus_details_graveyard.insert(old_bus_details);
}

void AudioServer::set_playback_all_bus_volumes_linear(Ref<AudioStreamPlayback> p_playback, Vector<AudioFrame> p_volumes) {
	ERR_FAIL_COND(p_playback.is_null());
	ERR_FAIL_COND(p_volumes.size() != AuSC::MAX_CHANNELS_PER_BUS);

	HashMap<StringName, Vector<AudioFrame>> map;

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}
	for (int bus_idx = 0; bus_idx < AuSC::MAX_BUSES_PER_PLAYBACK; bus_idx++) {
		if (playback_node->bus_details.load()->bus_active[bus_idx]) {
			map[playback_node->bus_details.load()->bus[bus_idx]] = p_volumes;
		}
	}

	set_playback_bus_volumes_linear(p_playback, map);
}

void AudioServer::set_playback_pitch_scale(Ref<AudioStreamPlayback> p_playback, float p_pitch_scale) {
	ERR_FAIL_COND(p_playback.is_null());

	// Samples.
	if (p_playback->get_is_sample() && p_playback->get_sample_playback().is_valid()) {
		Ref<AudioSamplePlayback> sample_playback = p_playback->get_sample_playback();
		AudioServer::get_singleton()->update_sample_playback_pitch_scale(sample_playback, p_pitch_scale);
		return;
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}

	playback_node->pitch_scale.set(p_pitch_scale);
}

void AudioServer::set_playback_paused(Ref<AudioStreamPlayback> p_playback, bool p_paused) {
	ERR_FAIL_COND(p_playback.is_null());

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}

	AudioStreamPlaybackListNode::PlaybackState new_state, old_state;
	do {
		old_state = playback_node->state.load();
		new_state = p_paused ? AudioStreamPlaybackListNode::FADE_OUT_TO_PAUSE : AudioStreamPlaybackListNode::PLAYING;
		if (!p_paused && old_state == AudioStreamPlaybackListNode::PLAYING) {
			return; // No-op.
		}
		if (p_paused && (old_state == AudioStreamPlaybackListNode::PAUSED || old_state == AudioStreamPlaybackListNode::FADE_OUT_TO_PAUSE)) {
			return; // No-op.
		}

	} while (!playback_node->state.compare_exchange_strong(old_state, new_state));
}

void AudioServer::set_playback_highshelf_params(Ref<AudioStreamPlayback> p_playback, float p_gain, float p_attenuation_cutoff_hz) {
	ERR_FAIL_COND(p_playback.is_null());

	// Samples.
	if (p_playback->get_is_sample() && p_playback->get_sample_playback().is_valid()) {
		AudioDriver::get_singleton()->set_sample_playback_highshelf_params(p_playback->get_sample_playback(), p_gain, p_attenuation_cutoff_hz);
		return;
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}

	playback_node->attenuation_filter_cutoff_hz.set(p_attenuation_cutoff_hz);
	playback_node->highshelf_gain.set(p_gain);
}

void AudioServer::set_playback_hrtf(Ref<AudioStreamPlayback> p_playback, bool p_enabled, const Vector3 &p_direction) {
	ERR_FAIL_COND(p_playback.is_null());

	// Samples.
	if (p_playback->get_is_sample() && p_playback->get_sample_playback().is_valid()) {
		AudioDriver::get_singleton()->set_sample_playback_hrtf(p_playback->get_sample_playback(), p_enabled, p_direction);
		return;
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}

	playback_node->hrtf_direction_x.set(p_direction.x);
	playback_node->hrtf_direction_y.set(p_direction.y);
	playback_node->hrtf_direction_z.set(p_direction.z);
	if (p_enabled) {
		playback_node->hrtf_enabled.set();
	} else {
		playback_node->hrtf_enabled.clear();
	}
}

void AudioServer::set_playback_occlusion(Ref<AudioStreamPlayback> p_playback, float p_gain, float p_cutoff_hz, float p_low_gain) {
	ERR_FAIL_COND(p_playback.is_null());
	// A sound that takes no part in occlusion is not attenuated either.
	const float cutoff_hz = p_cutoff_hz > 0.0f ? p_cutoff_hz : 0.0f;
	const float gain = cutoff_hz > 0.0f ? CLAMP(p_gain, 0.0f, 1.0f) : 1.0f;
	const float low_gain = cutoff_hz > 0.0f ? CLAMP(p_low_gain, 1.0f / AudioOcclusion::MAX_LOW_GAIN, AudioOcclusion::MAX_LOW_GAIN) : 1.0f;

	// Samples.
	if (p_playback->get_is_sample() && p_playback->get_sample_playback().is_valid()) {
		AudioDriver::get_singleton()->set_sample_playback_occlusion(p_playback->get_sample_playback(), gain, cutoff_hz, low_gain);
		return;
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}

	playback_node->occlusion_gain.set(gain);
	playback_node->occlusion_cutoff_hz.set(cutoff_hz);
	playback_node->occlusion_low_gain.set(low_gain);
}

bool AudioServer::is_early_reflections_supported() const {
	return AudioDriver::get_singleton() && AudioDriver::get_singleton()->is_early_reflections_supported();
}

void AudioServer::set_playback_reflections(Ref<AudioStreamPlayback> p_playback, const AudioReflections::Taps &p_taps, const StringName &p_bus) {
	ERR_FAIL_COND(p_playback.is_null());

	// Samples.
	if (p_playback->get_is_sample() && p_playback->get_sample_playback().is_valid()) {
		AudioDriver::get_singleton()->set_sample_playback_reflections(p_playback->get_sample_playback(), p_taps, MAX(get_bus_index(p_bus), 0));
		return;
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node || (!playback_node->reflection_line && p_taps.is_silent())) {
		return;
	}
	if (playback_node->reflection_line && playback_node->reflection_bus == p_bus && playback_node->reflection_taps == p_taps) {
		return;
	}
	AudioReflectionDelayLine *line = nullptr;
	if (!playback_node->reflection_line) {
		// Allocated here, not on the mixer thread.
		line = memnew(AudioReflectionDelayLine);
		line->init(get_mix_rate());
	}
	lock();
	if (line) {
		playback_node->reflection_line = line;
	}
	playback_node->reflection_taps = p_taps;
	playback_node->reflection_bus = p_bus;
	unlock();
}

void AudioServer::set_early_reflection_stats(int p_sounds, int p_taps, int p_rays, uint64_t p_usec) {
	reflection_stats_sounds = p_sounds;
	reflection_stats_taps = p_taps;
	reflection_stats_rays = p_rays;
	reflection_stats_usec = p_usec;
}

Dictionary AudioServer::get_early_reflection_stats() const {
	Dictionary stats;
	stats["sounds"] = reflection_stats_sounds;
	stats["taps"] = reflection_stats_taps;
	stats["rays"] = reflection_stats_rays;
	stats["usec"] = reflection_stats_usec;
	return stats;
}

void AudioServer::set_occlusion_enabled(bool p_enabled) {
	if (p_enabled) {
		occlusion_enabled.set();
	} else {
		occlusion_enabled.clear();
	}
}

bool AudioServer::is_occlusion_enabled() const {
	return occlusion_enabled.is_set();
}

void AudioServer::set_occlusion_quality(AuSE::OcclusionQuality p_quality) {
	ERR_FAIL_INDEX((int)p_quality, (int)AuSE::OCCLUSION_QUALITY_MAX);
	occlusion_quality.set((int)p_quality);
}

AuSE::OcclusionQuality AudioServer::get_occlusion_quality() const {
	return (AuSE::OcclusionQuality)occlusion_quality.get();
}

bool AudioServer::is_occlusion_supported() const {
#ifdef PHYSICS_3D_DISABLED
	return false;
#else
	return AudioDriver::get_singleton() && AudioDriver::get_singleton()->is_occlusion_supported();
#endif
}

bool AudioServer::is_occlusion_active() const {
	return occlusion_enabled.is_set() && is_occlusion_supported();
}

void AudioServer::set_occlusion_stats(int p_sources, int p_rays, uint64_t p_usec, int p_searches) {
	occlusion_stats_searches = p_searches;
	occlusion_stats_sources = p_sources;
	occlusion_stats_rays = p_rays;
	occlusion_stats_usec = p_usec;
}

Dictionary AudioServer::get_occlusion_stats() const {
	Dictionary stats;
	stats["sources"] = occlusion_stats_sources;
	stats["rays"] = occlusion_stats_rays;
	stats["usec"] = occlusion_stats_usec;
	stats["searches"] = occlusion_stats_searches;
	return stats;
}

void AudioServer::set_playback_reverb_send(Ref<AudioStreamPlayback> p_playback, float p_send, int p_zone, float p_listener_send, const StringName &p_bus) {
	ERR_FAIL_COND(p_playback.is_null());
	const float send = MAX(p_send, 0.0f);
	const int zone = CLAMP(p_zone, 0, AudioReverb::MAX_ZONES - 1);
	const float listener_send = zone > 0 ? MAX(p_listener_send, 0.0f) : 0.0f;

	// Samples.
	if (p_playback->get_is_sample() && p_playback->get_sample_playback().is_valid()) {
		AudioDriver::get_singleton()->set_sample_playback_reverb_send(p_playback->get_sample_playback(), send, zone, listener_send, MAX(get_bus_index(p_bus), 0));
		return;
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}
	if ((send > 0.0f || listener_send > 0.0f) && !reverb_native_used) {
		// The first Stream playback that sends: the convolver gets the impulse response, and the ones after it.
		reverb_native_used = true;
		for (int z = 0; z < AudioReverb::MAX_ZONES; z++) {
			_hand_reverb_impulse_to_mixer(z);
		}
	}
	if (playback_node->reverb_source_bus != p_bus) {
		// A StringName is not safe to swap under the mixer; it changes rarely.
		lock();
		playback_node->reverb_source_bus = p_bus;
		unlock();
	}
	playback_node->reverb_zone.set(zone);
	playback_node->reverb_listener_send.set(listener_send);
	playback_node->reverb_send.set(send);
}

void AudioServer::_hand_reverb_impulse_to_mixer(int p_zone) {
	if (reverb_impulse[p_zone].is_null() || !reverb_native_used) {
		return;
	}
	// Taking the spectra is the expensive part, and does not belong on the mixer thread.
	reverb_impulse[p_zone]->prepare();
	lock();
	reverb_pending[p_zone] = reverb_impulse[p_zone];
	unlock();
}

void AudioServer::set_reverb_per_room(bool p_enabled) {
	if (p_enabled) {
		reverb_per_room.set();
	} else {
		reverb_per_room.clear();
	}
}

bool AudioServer::is_reverb_per_room() const {
	return reverb_per_room.is_set();
}

void AudioServer::set_reverb_enabled(bool p_enabled) {
	if (p_enabled) {
		reverb_enabled.set();
	} else {
		reverb_enabled.clear();
	}
}

bool AudioServer::is_reverb_enabled() const {
	return reverb_enabled.is_set();
}

void AudioServer::set_reverb_quality(AuSE::ReverbQuality p_quality) {
	ERR_FAIL_INDEX((int)p_quality, (int)AuSE::REVERB_QUALITY_MAX);
	reverb_quality.set((int)p_quality);
}

AuSE::ReverbQuality AudioServer::get_reverb_quality() const {
	return (AuSE::ReverbQuality)reverb_quality.get();
}

void AudioServer::set_reverb_bus(const StringName &p_bus) {
	lock();
	reverb_bus = p_bus.is_empty() ? StringName(SceneStringName(Master)) : p_bus;
	unlock();
	_update_sample_reverb_bus();
}

StringName AudioServer::get_reverb_bus() const {
	return reverb_bus;
}

void AudioServer::_update_sample_reverb_bus() {
	if (!AudioDriver::get_singleton()) {
		return;
	}
	// A name no bus has is Master, as in the mixer.
	AudioDriver::get_singleton()->set_sample_reverb_bus(MAX(get_bus_index(reverb_bus), 0));
}

void AudioServer::set_reverb_level_db(float p_level_db) {
	reverb_level_db.set(CLAMP(p_level_db, -80.0f, 24.0f));
	if (AudioDriver::get_singleton()) {
		AudioDriver::get_singleton()->set_sample_reverb_level(Math::db_to_linear(reverb_level_db.get()));
	}
}

float AudioServer::get_reverb_level_db() const {
	return reverb_level_db.get();
}

bool AudioServer::is_reverb_supported() const {
#ifdef PHYSICS_3D_DISABLED
	return false;
#else
	return AudioDriver::get_singleton() && AudioDriver::get_singleton()->is_reverb_supported();
#endif
}

bool AudioServer::is_reverb_active() const {
	return reverb_enabled.is_set() && is_reverb_supported();
}

void AudioServer::set_reverb_impulse(const Ref<AudioReverbImpulse> &p_impulse, int p_zone) {
	ERR_FAIL_INDEX(p_zone, AudioReverb::MAX_ZONES);
	reverb_impulse[p_zone] = p_impulse;
	if (p_impulse.is_null()) {
		return;
	}
	if (AudioDriver::get_singleton()) {
		AudioDriver::get_singleton()->set_sample_reverb_impulse(p_impulse, p_zone);
	}
	_hand_reverb_impulse_to_mixer(p_zone);
}

void AudioServer::set_reverb_stats(int p_paths, int p_rays, uint64_t p_usec, float p_impulse_seconds, bool p_new_impulse, int p_zones, uint64_t p_assign_usec, int p_assign_rays) {
	reverb_stats_zones = p_zones;
	reverb_stats_assign_usec = p_assign_usec;
	reverb_stats_assign_rays = p_assign_rays;
	reverb_stats_estimates++;
	reverb_stats_total_usec += p_usec;
	reverb_stats_paths = p_paths;
	reverb_stats_rays = p_rays;
	reverb_stats_usec = p_usec;
	reverb_stats_length = p_impulse_seconds;
	if (p_new_impulse) {
		reverb_stats_updates++;
	}
}

Dictionary AudioServer::get_reverb_stats() const {
	Dictionary stats;
	stats["paths"] = reverb_stats_paths;
	stats["rays"] = reverb_stats_rays;
	stats["usec"] = reverb_stats_usec;
	stats["impulse_seconds"] = reverb_stats_length;
	stats["impulses"] = reverb_stats_updates;
	stats["zones"] = reverb_stats_zones;
	stats["estimates"] = reverb_stats_estimates;
	stats["assign_usec"] = reverb_stats_assign_usec;
	stats["assign_rays"] = reverb_stats_assign_rays;
	stats["total_usec"] = reverb_stats_total_usec;
	return stats;
}

Dictionary AudioServer::get_reverb_impulse(int p_zone) const {
	Dictionary result;
	ERR_FAIL_INDEX_V(p_zone, AudioReverb::MAX_ZONES, result);
	const Ref<AudioReverbImpulse> &impulse = reverb_impulse[p_zone];
	if (impulse.is_null()) {
		return result;
	}
	PackedFloat32Array left;
	PackedFloat32Array right;
	left.resize(impulse->get_frames());
	right.resize(impulse->get_frames());
	for (int i = 0; i < impulse->get_frames(); i++) {
		left.write[i] = impulse->get_channel(0)[i];
		right.write[i] = impulse->get_channel(1)[i];
	}
	result["rate"] = impulse->get_rate();
	result["left"] = left;
	result["right"] = right;
	return result;
}

void AudioServer::_occlusion_material_changed() {
	occlusion_materials_version++;
}

void AudioServer::set_occlusion_layer_material(int p_layer_number, const Ref<AcousticMaterial> &p_material) {
	ERR_FAIL_COND_MSG(p_layer_number < 1 || p_layer_number > 32, "Physics layer number must be between 1 and 32 inclusive.");
	Ref<AcousticMaterial> &slot = occlusion_layer_materials[p_layer_number - 1];
	if (slot == p_material) {
		return;
	}
	const Callable changed = callable_mp(this, &AudioServer::_occlusion_material_changed);
	if (slot.is_valid()) {
		slot->disconnect_changed(changed);
	}
	slot = p_material;
	if (slot.is_valid()) {
		slot->connect_changed(changed);
	}
	_occlusion_material_changed();
}

Ref<AcousticMaterial> AudioServer::get_occlusion_layer_material(int p_layer_number) const {
	ERR_FAIL_COND_V_MSG(p_layer_number < 1 || p_layer_number > 32, Ref<AcousticMaterial>(), "Physics layer number must be between 1 and 32 inclusive.");
	return occlusion_layer_materials[p_layer_number - 1];
}

void AudioServer::set_occlusion_default_material(const Ref<AcousticMaterial> &p_material) {
	if (occlusion_default_material == p_material) {
		return;
	}
	const Callable changed = callable_mp(this, &AudioServer::_occlusion_material_changed);
	if (occlusion_default_material.is_valid()) {
		occlusion_default_material->disconnect_changed(changed);
	}
	occlusion_default_material = p_material;
	if (occlusion_default_material.is_valid()) {
		occlusion_default_material->connect_changed(changed);
	}
	_occlusion_material_changed();
}

Ref<AcousticMaterial> AudioServer::get_occlusion_default_material() const {
	return occlusion_default_material;
}

void AudioServer::_ensure_hrtf_set() {
	if (hrtf_set_ref.is_valid()) {
		return;
	}
	hrtf_set_ref = AudioHRTFSet::create_builtin((int)get_mix_rate());
	ERR_FAIL_COND(hrtf_set_ref.is_null());
	hrtf_set.store(hrtf_set_ref.ptr());
	if (AudioDriver::get_singleton()) {
		AudioDriver::get_singleton()->set_sample_hrtf_set(hrtf_set_ref);
		AudioDriver::get_singleton()->set_sample_hrtf_quality((AuSE::HRTFQuality)hrtf_quality.get());
	}
}

void AudioServer::set_hrtf_enabled(bool p_enabled) {
	if (p_enabled) {
		_ensure_hrtf_set();
		hrtf_enabled.set();
	} else {
		hrtf_enabled.clear();
	}
}

bool AudioServer::is_hrtf_enabled() const {
	return hrtf_enabled.is_set();
}

void AudioServer::set_hrtf_quality(AuSE::HRTFQuality p_quality) {
	ERR_FAIL_INDEX((int)p_quality, (int)AuSE::HRTF_QUALITY_MAX);
	hrtf_quality.set((int)p_quality);
	if (hrtf_set_ref.is_valid() && AudioDriver::get_singleton()) {
		AudioDriver::get_singleton()->set_sample_hrtf_quality(p_quality);
	}
}

AuSE::HRTFQuality AudioServer::get_hrtf_quality() const {
	return (AuSE::HRTFQuality)hrtf_quality.get();
}

bool AudioServer::is_hrtf_supported() const {
	return AudioDriver::get_singleton() && AudioDriver::get_singleton()->is_hrtf_supported();
}

bool AudioServer::is_hrtf_active() const {
	return hrtf_enabled.is_set() && is_hrtf_supported() && get_speaker_mode() == AuSE::SPEAKER_MODE_STEREO;
}

bool AudioServer::is_playback_active(Ref<AudioStreamPlayback> p_playback) {
	ERR_FAIL_COND_V(p_playback.is_null(), false);

	if (p_playback->get_is_sample()) {
		if (p_playback->get_sample_playback().is_valid()) {
			return sample_playback_list.has(p_playback->get_sample_playback());
		} else {
			return false;
		}
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return false;
	}

	return playback_node->state.load() == AudioStreamPlaybackListNode::PLAYING;
}

float AudioServer::get_playback_position(Ref<AudioStreamPlayback> p_playback) {
	ERR_FAIL_COND_V(p_playback.is_null(), 0);

	// Samples.
	if (p_playback->get_is_sample() && p_playback->get_sample_playback().is_valid()) {
		Ref<AudioSamplePlayback> sample_playback = p_playback->get_sample_playback();
		return AudioServer::get_singleton()->get_sample_playback_position(sample_playback);
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return 0;
	}

	return playback_node->stream_playback->get_playback_position();
}

bool AudioServer::is_playback_paused(Ref<AudioStreamPlayback> p_playback) {
	ERR_FAIL_COND_V(p_playback.is_null(), false);

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return false;
	}

	return playback_node->state.load() == AudioStreamPlaybackListNode::PAUSED || playback_node->state.load() == AudioStreamPlaybackListNode::FADE_OUT_TO_PAUSE;
}

uint64_t AudioServer::get_mix_count() const {
	return mix_count;
}

uint64_t AudioServer::get_mixed_frames() const {
	return mix_frames;
}

String AudioServer::get_driver_name() const {
	return AudioDriver::get_singleton()->get_name();
}

void AudioServer::notify_listener_changed() {
	for (CallbackItem *ci : listener_changed_callback_list) {
		ci->callback(ci->userdata);
	}
}

void AudioServer::init_channels_and_buffers() {
	channel_count = get_channel_count();
	temp_buffer.resize(channel_count);
	mix_buffer.resize(buffer_size + AuSC::LOOKAHEAD_BUFFER_SIZE);
	for (int z = 0; z < AudioReverb::MAX_ZONES; z++) {
		reverb_mix[z].resize(buffer_size);
	}

	for (int i = 0; i < temp_buffer.size(); i++) {
		temp_buffer.write[i].resize(buffer_size);
	}

	for (int i = 0; i < buses.size(); i++) {
		buses[i]->channels.resize(channel_count);
		for (int j = 0; j < channel_count; j++) {
			buses.write[i]->channels.write[j].buffer.resize(buffer_size);
		}
		_update_bus_effects(i);
	}
}

void AudioServer::init() {
	channel_disable_threshold_db = GLOBAL_DEF_RST(PropertyInfo(Variant::FLOAT, "audio/buses/channel_disable_threshold_db", PROPERTY_HINT_RANGE, "-80,0,0.1,suffix:dB"), -60.0);
	channel_disable_frames = float(GLOBAL_DEF_RST(PropertyInfo(Variant::FLOAT, "audio/buses/channel_disable_time", PROPERTY_HINT_RANGE, "0,5,0.01,or_greater"), 2.0)) * get_mix_rate();
	// TODO: Buffer size is hardcoded for now. This would be really nice to have as a project setting because currently it limits audio latency to an absolute minimum of 11ms with default mix rate, but there's some additional work required to make that happen. See TODOs in `_mix_step_for_channel`.
	// When this becomes a project setting, it should be specified in milliseconds rather than raw sample count, because 512 samples at 192khz is shorter than it is at 48khz, for example.
	buffer_size = 512;

	init_channels_and_buffers();

	mix_count = 0;
	set_bus_count(1);
	set_bus_name(0, "Master");

	if (AudioDriver::get_singleton()) {
		AudioDriver::get_singleton()->start();
		AudioDriver::get_singleton()->set_sample_bus_count(1);
	}

#ifdef TOOLS_ENABLED
	set_edited(false); //avoid editors from thinking this was edited
#endif

	GLOBAL_DEF_RST(PropertyInfo(Variant::INT, "audio/video/video_delay_compensation_ms", PROPERTY_HINT_RANGE, "-1000,1000,1,suffix:ms"), 0);

	hrtf_quality.set((int)GLOBAL_DEF(PropertyInfo(Variant::INT, "audio/general/3d_hrtf_quality", PROPERTY_HINT_ENUM, "Low,Medium,High"), (int)AuSE::HRTF_QUALITY_MEDIUM));
	if (GLOBAL_DEF("audio/general/3d_hrtf", false)) {
		set_hrtf_enabled(true);
	}

	occlusion_quality.set((int)GLOBAL_DEF(PropertyInfo(Variant::INT, "audio/general/3d_occlusion_quality", PROPERTY_HINT_ENUM, "Low,Medium,High"), (int)AuSE::OCCLUSION_QUALITY_MEDIUM));
	set_occlusion_enabled(GLOBAL_DEF("audio/general/3d_occlusion", false));
	set_diffraction_enabled(GLOBAL_DEF("audio/general/3d_diffraction", true));
	set_early_reflections_enabled(GLOBAL_DEF("audio/general/3d_early_reflections", false));
	reverb_quality.set((int)GLOBAL_DEF(PropertyInfo(Variant::INT, "audio/general/3d_reverb_quality", PROPERTY_HINT_ENUM, "Low,Medium,High"), (int)AuSE::REVERB_QUALITY_MEDIUM));
	set_reverb_bus(GLOBAL_DEF(PropertyInfo(Variant::STRING_NAME, "audio/general/3d_reverb_bus"), "Master"));
	set_reverb_level_db(GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "audio/general/3d_reverb_level_db", PROPERTY_HINT_RANGE, "-60,12,0.1,suffix:dB"), 0.0f));
	set_reverb_per_room(GLOBAL_DEF("audio/general/3d_reverb_per_room", true));
	set_reverb_enabled(GLOBAL_DEF("audio/general/3d_reverb", false));
	{
		// The acoustic material of each physics layer: a resource path, or none for the default material.
		const PropertyInfo material_info(Variant::STRING, "", PROPERTY_HINT_FILE, "*.tres,*.res");
		PropertyInfo info = material_info;
		info.name = "audio/acoustics/default_material";
		const String default_path = GLOBAL_DEF(info, "");
		if (!default_path.is_empty()) {
			set_occlusion_default_material(ResourceLoader::load(default_path, "AcousticMaterial"));
		}
		for (int layer = 1; layer <= 32; layer++) {
			info.name = vformat("audio/acoustics/layer_materials/layer_%d", layer);
			const String path = GLOBAL_DEF(info, "");
			if (!path.is_empty()) {
				set_occlusion_layer_material(layer, ResourceLoader::load(path, "AcousticMaterial"));
			}
		}
	}
}

void AudioServer::update() {
#ifdef DEBUG_ENABLED
	if (EngineDebugger::is_profiling(SNAME("servers"))) {
		// Driver time includes server time + effects times
		// Server time includes effects times
		uint64_t driver_time = AudioDriver::get_singleton()->get_profiling_time();
		uint64_t server_time = prof_time.get();

		// Subtract the server time from the driver time
		if (driver_time > server_time) {
			driver_time -= server_time;
		}

		Array values;

		for (int i = buses.size() - 1; i >= 0; i--) {
			Bus *bus = buses[i];
			if (bus->bypass) {
				continue;
			}

			for (int j = 0; j < bus->effects.size(); j++) {
				if (!bus->effects[j].enabled) {
					continue;
				}

				values.push_back(String(bus->name) + bus->effects[j].effect->get_name());
				values.push_back(USEC_TO_SEC(bus->effects[j].prof_time));

				// Subtract the effect time from the driver and server times
				if (driver_time > bus->effects[j].prof_time) {
					driver_time -= bus->effects[j].prof_time;
				}
				if (server_time > bus->effects[j].prof_time) {
					server_time -= bus->effects[j].prof_time;
				}
			}
		}

		values.push_back("audio_server");
		values.push_back(USEC_TO_SEC(server_time));
		values.push_back("audio_driver");
		values.push_back(USEC_TO_SEC(driver_time));

		values.push_front("audio_thread");
		EngineDebugger::profiler_add_frame_data("servers", values);
	}

	// Reset profiling times
	for (int i = buses.size() - 1; i >= 0; i--) {
		Bus *bus = buses[i];
		if (bus->bypass) {
			continue;
		}

		for (int j = 0; j < bus->effects.size(); j++) {
			if (!bus->effects[j].enabled) {
				continue;
			}

			bus->effects.write[j].prof_time = 0;
		}
	}

	AudioDriver::get_singleton()->reset_profiling_time();
	prof_time.set(0);
#endif

	for (CallbackItem *ci : update_callback_list) {
		ci->callback(ci->userdata);
	}

	int playing_mix_callbacks = 0;
	for (CallbackItem *ci : mix_callback_list) {
		if (ci->is_playing) {
			playing_mix_callbacks++;
		}
	}

	if (AudioDriver::get_singleton()->can_output_device_sleep()) {
		if (playback_stream_count.get() == 0 && playing_mix_callbacks == 0) {
			uint64_t now_msec = OS::get_singleton()->get_ticks_msec();
			if (playback_stream_idle_since_msec == 0) {
				playback_stream_idle_since_msec = now_msec;
			} else if (now_msec - playback_stream_idle_since_msec >= AUDIO_DRIVER_SLEEP_DELAY_MSEC) {
				_set_output_driver_sleep(true);
			}
		} else {
			playback_stream_idle_since_msec = 0;
			_set_output_driver_sleep(false);
		}
	}

	_cleanup_lists();
}

void AudioServer::_cleanup_lists() {
	mix_callback_list.maybe_cleanup();
	update_callback_list.maybe_cleanup();
	listener_changed_callback_list.maybe_cleanup();
	playback_list.maybe_cleanup();
	for (AudioStreamPlaybackBusDetails *bus_details : bus_details_graveyard_frame_old) {
		bus_details_graveyard_frame_old.erase(bus_details, [](AudioStreamPlaybackBusDetails *d) { delete d; });
	}
	for (AudioStreamPlaybackBusDetails *bus_details : bus_details_graveyard) {
		bus_details_graveyard_frame_old.insert(bus_details);
		bus_details_graveyard.erase(bus_details);
	}
	bus_details_graveyard.maybe_cleanup();
	bus_details_graveyard_frame_old.maybe_cleanup();
}

void AudioServer::load_default_bus_layout() {
	String layout_path = GLOBAL_GET("audio/buses/default_bus_layout");

	if (ResourceLoader::exists(layout_path)) {
		Ref<AudioBusLayout> default_layout = ResourceLoader::load(layout_path);
		if (default_layout.is_valid()) {
			set_bus_layout(default_layout);
		}
	}
}

void AudioServer::finish() {
	for (int i = 0; i < AudioDriverManager::get_driver_count(); i++) {
		AudioDriverManager::get_driver(i)->finish();
	}

	// Nothing mixes any more. Free the playbacks still listed (a sound playing, or stopped and still fading out,
	// at quit) and the ones erased but waiting for update()'s cleanup: otherwise their streams leak at exit.
	for (AudioStreamPlaybackListNode *playback : playback_list) {
		_delete_stream_playback_list_node(playback);
	}
	playback_list.maybe_cleanup();
	for (AudioStreamPlaybackBusDetails *bus_details : bus_details_graveyard_frame_old) {
		bus_details_graveyard_frame_old.erase(bus_details, [](AudioStreamPlaybackBusDetails *d) { delete d; });
	}
	for (AudioStreamPlaybackBusDetails *bus_details : bus_details_graveyard) {
		bus_details_graveyard.erase(bus_details, [](AudioStreamPlaybackBusDetails *d) { delete d; });
	}
	bus_details_graveyard.maybe_cleanup();
	bus_details_graveyard_frame_old.maybe_cleanup();
	sample_playback_list.clear();

	for (int i = 0; i < buses.size(); i++) {
		memdelete(buses[i]);
	}

	buses.clear();
}

/* MISC config */

void AudioServer::lock() {
	AudioDriver::get_singleton()->lock();
}

void AudioServer::unlock() {
	AudioDriver::get_singleton()->unlock();
}

AuSE::SpeakerMode AudioServer::get_speaker_mode() const {
	return (AuSE::SpeakerMode)AudioDriver::get_singleton()->get_speaker_mode();
}

float AudioServer::get_mix_rate() const {
	return AudioDriver::get_singleton()->get_mix_rate();
}

float AudioServer::get_input_mix_rate() const {
	return AudioDriver::get_singleton()->get_input_mix_rate();
}

float AudioServer::read_output_peak_db() const {
	return 0;
}

AudioServer *AudioServer::get_singleton() {
	return singleton;
}

double AudioServer::get_output_latency() const {
	return AudioDriver::get_singleton()->get_latency();
}

double AudioServer::get_time_to_next_mix() const {
	return AudioDriver::get_singleton()->get_time_to_next_mix();
}

double AudioServer::get_time_since_last_mix() const {
	return AudioDriver::get_singleton()->get_time_since_last_mix();
}

AudioServer *AudioServer::singleton = nullptr;

void AudioServer::add_update_callback(AudioCallback p_callback, void *p_userdata) {
	CallbackItem *ci = new CallbackItem();
	ci->callback = p_callback;
	ci->userdata = p_userdata;
	update_callback_list.insert(ci);
}

void AudioServer::remove_update_callback(AudioCallback p_callback, void *p_userdata) {
	for (CallbackItem *ci : update_callback_list) {
		if (ci->callback == p_callback && ci->userdata == p_userdata) {
			update_callback_list.erase(ci, [](CallbackItem *c) { delete c; });
		}
	}
}

void AudioServer::add_mix_callback(AudioCallback p_callback, void *p_userdata) {
	CallbackItem *ci = new CallbackItem();
	ci->callback = p_callback;
	ci->userdata = p_userdata;
	mix_callback_list.insert(ci);
}

void AudioServer::set_mix_callback_state(AudioCallback p_callback, void *p_userdata, bool p_is_playing) {
	for (CallbackItem *ci : mix_callback_list) {
		if (ci->callback == p_callback && ci->userdata == p_userdata) {
			ci->is_playing = p_is_playing;
		}
	}
}

void AudioServer::remove_mix_callback(AudioCallback p_callback, void *p_userdata) {
	for (CallbackItem *ci : mix_callback_list) {
		if (ci->callback == p_callback && ci->userdata == p_userdata) {
			mix_callback_list.erase(ci, [](CallbackItem *c) { delete c; });
		}
	}
}

void AudioServer::add_listener_changed_callback(AudioCallback p_callback, void *p_userdata) {
	CallbackItem *ci = new CallbackItem();
	ci->callback = p_callback;
	ci->userdata = p_userdata;
	listener_changed_callback_list.insert(ci);
}

void AudioServer::remove_listener_changed_callback(AudioCallback p_callback, void *p_userdata) {
	for (CallbackItem *ci : listener_changed_callback_list) {
		if (ci->callback == p_callback && ci->userdata == p_userdata) {
			listener_changed_callback_list.erase(ci, [](CallbackItem *c) { delete c; });
		}
	}
}

void AudioServer::set_bus_layout(const Ref<AudioBusLayout> &p_bus_layout) {
	sample_effects_clean_buses.clear();
	ERR_FAIL_COND(p_bus_layout.is_null() || p_bus_layout->buses.is_empty());

	lock();
	for (int i = 0; i < buses.size(); i++) {
		memdelete(buses[i]);
	}
	buses.resize(p_bus_layout->buses.size());
	bus_map.clear();

	for (int i = 0; i < p_bus_layout->buses.size(); i++) {
		Bus *bus = memnew(Bus);
		if (i == 0) {
			bus->name = SceneStringName(Master);
		} else {
			bus->name = p_bus_layout->buses[i].name;
			bus->send = p_bus_layout->buses[i].send;
		}

		bus->solo = p_bus_layout->buses[i].solo;
		bus->mute = p_bus_layout->buses[i].mute;
		bus->bypass = p_bus_layout->buses[i].bypass;
		bus->volume_db = p_bus_layout->buses[i].volume_db;

		for (int j = 0; j < p_bus_layout->buses[i].effects.size(); j++) {
			Ref<AudioEffect> fx = p_bus_layout->buses[i].effects[j].effect;

			if (fx.is_valid()) {
				Bus::Effect bfx;
				bfx.effect = fx;
				bfx.enabled = p_bus_layout->buses[i].effects[j].enabled;
#ifdef DEBUG_ENABLED
				bfx.prof_time = 0;
#endif
				bus->effects.push_back(bfx);
			}
		}

		bus_map[bus->name] = bus;
		buses.write[i] = bus;

		buses[i]->channels.resize(channel_count);
		for (int j = 0; j < channel_count; j++) {
			buses.write[i]->channels.write[j].buffer.resize(buffer_size);
		}
		_update_bus_effects(i);
	}
#ifdef TOOLS_ENABLED
	set_edited(false);
#endif
	unlock();

	// Samples bus sync. Only once every bus exists: a send is resolved by name, and may name a later bus.
	AudioDriver::get_singleton()->set_sample_bus_count(buses.size());
	for (int i = 0; i < buses.size(); i++) {
		if (i > 0) {
			AudioDriver::get_singleton()->set_sample_bus_send(i, buses[i]->send);
		}
		AudioDriver::get_singleton()->set_sample_bus_solo(i, buses[i]->solo);
		AudioDriver::get_singleton()->set_sample_bus_mute(i, buses[i]->mute);
		AudioDriver::get_singleton()->set_sample_bus_volume_db(i, buses[i]->volume_db);
	}
	_update_sample_reverb_bus();
}

Ref<AudioBusLayout> AudioServer::generate_bus_layout() const {
	Ref<AudioBusLayout> state;
	state.instantiate();

	state->buses.resize(buses.size());

	for (int i = 0; i < buses.size(); i++) {
		state->buses.write[i].name = buses[i]->name;
		state->buses.write[i].send = buses[i]->send;
		state->buses.write[i].mute = buses[i]->mute;
		state->buses.write[i].solo = buses[i]->solo;
		state->buses.write[i].bypass = buses[i]->bypass;
		state->buses.write[i].volume_db = buses[i]->volume_db;
		for (int j = 0; j < buses[i]->effects.size(); j++) {
			AudioBusLayout::Bus::Effect fx;
			fx.effect = buses[i]->effects[j].effect;
			fx.enabled = buses[i]->effects[j].enabled;
			state->buses.write[i].effects.push_back(fx);
		}
	}

	return state;
}

PackedStringArray AudioServer::get_output_device_list() {
	return AudioDriver::get_singleton()->get_output_device_list();
}

String AudioServer::get_output_device() {
	return AudioDriver::get_singleton()->get_output_device();
}

void AudioServer::set_output_device(const String &p_name) {
	AudioDriver::get_singleton()->set_output_device(p_name);
}

PackedStringArray AudioServer::get_input_device_list() {
	return AudioDriver::get_singleton()->get_input_device_list();
}

String AudioServer::get_input_device() {
	return AudioDriver::get_singleton()->get_input_device();
}

void AudioServer::set_input_device(const String &p_name) {
	AudioDriver::get_singleton()->set_input_device(p_name);
}

Error AudioServer::set_input_device_active(bool p_is_active) {
	if (input_device_active == p_is_active) {
		return OK;
	}
	if (p_is_active) {
		if (!GLOBAL_GET("audio/driver/enable_input")) {
			WARN_PRINT("You must enable the project setting \"audio/driver/enable_input\" to use audio capture.");
			return FAILED;
		}

		input_buffer_ofs = 0;
		const Error err = AudioDriver::get_singleton()->input_start();
		input_device_active = err == OK;
		return err;
	} else {
		input_device_active = false;
		return AudioDriver::get_singleton()->input_stop();
	}
}

int AudioServer::get_input_frames_available() {
	AudioDriver *ad = AudioDriver::get_singleton();
	ad->lock();
	int64_t input_position = ad->get_input_position();
	if (input_position < input_buffer_ofs) {
		input_position += ad->get_input_buffer().size();
	}
	ad->unlock();
	return (int)((input_position - input_buffer_ofs) / 2); // Buffer is stereo.
}

int AudioServer::get_input_buffer_length_frames() {
	AudioDriver *ad = AudioDriver::get_singleton();
	ad->lock();
	int buffsize = ad->get_input_buffer().size();
	ad->unlock();
	return buffsize / 2;
}

PackedVector2Array AudioServer::get_input_frames(int p_frames) {
	PackedVector2Array ret;
	AudioDriver *ad = AudioDriver::get_singleton();
	ad->lock();
	int input_position = ad->get_input_position();
	Vector<int32_t> buf = ad->get_input_buffer();
	if (input_position < input_buffer_ofs) {
		input_position += buf.size();
	}
	if ((input_buffer_ofs + p_frames * 2 <= input_position) && (p_frames >= 0)) {
		ret.resize(p_frames);
		for (int i = 0; i < p_frames; i++) {
			float l = (buf[input_buffer_ofs++] >> 16) / 32768.f;
			if (input_buffer_ofs >= buf.size()) {
				input_buffer_ofs = 0;
			}
			float r = (buf[input_buffer_ofs++] >> 16) / 32768.f;
			if (input_buffer_ofs >= buf.size()) {
				input_buffer_ofs = 0;
			}
			ret.write[i] = Vector2(l, r);
		}
	}
	ad->unlock();
	return ret;
}

void AudioServer::set_enable_tagging_used_audio_streams(bool p_enable) {
	tag_used_audio_streams = p_enable;
}

#ifdef TOOLS_ENABLED
void AudioServer::get_argument_options(const StringName &p_function, int p_idx, List<String> *r_options) const {
	const String pf = p_function;
	if ((p_idx == 0 && pf == "get_bus_index") || (p_idx == 1 && pf == "set_bus_send")) {
		for (const AudioServer::Bus *E : buses) {
			r_options->push_back(String(E->name).quote());
		}
	}

	Object::get_argument_options(p_function, p_idx, r_options);
}
#endif

AuSE::PlaybackType AudioServer::get_default_playback_type() const {
	int playback_type = GLOBAL_GET_CACHED(int, "audio/general/default_playback_type");
	ERR_FAIL_COND_V_MSG(
			playback_type < 0 || playback_type >= AuSE::PlaybackType::PLAYBACK_TYPE_MAX,
			AuSE::PlaybackType::PLAYBACK_TYPE_STREAM,
			vformat(R"(Project settings value (%s) for "audio/general/default_playback_type" is not supported)", playback_type));

	switch (playback_type) {
		case 1: {
			return AuSE::PlaybackType::PLAYBACK_TYPE_SAMPLE;
		} break;

		case 0:
		default: {
			return AuSE::PlaybackType::PLAYBACK_TYPE_STREAM;
		} break;
	}
}

bool AudioServer::is_stream_registered_as_sample(const Ref<AudioStream> &p_stream) {
	ERR_FAIL_COND_V_MSG(p_stream.is_null(), false, "Parameter p_stream is null.");
	return AudioDriver::get_singleton()->is_stream_registered_as_sample(p_stream);
}

void AudioServer::register_stream_as_sample(const Ref<AudioStream> &p_stream) {
	ERR_FAIL_COND_MSG(p_stream.is_null(), "Parameter p_stream is null.");
	ERR_FAIL_COND_MSG(!(p_stream->can_be_sampled()), "Parameter p_stream cannot be sampled.");
	Ref<AudioSample> sample = p_stream->generate_sample();
	register_sample(sample);
}

void AudioServer::unregister_stream_as_sample(const Ref<AudioStream> &p_stream) {
	ERR_FAIL_COND_MSG(p_stream.is_null(), "Parameter p_stream is null.");
	ERR_FAIL_COND_MSG(!(p_stream->can_be_sampled()), "Parameter p_stream cannot be sampled.");
	Ref<AudioSample> sample = p_stream->generate_sample();
	unregister_sample(sample);
}

void AudioServer::register_sample(const Ref<AudioSample> &p_sample) {
	ERR_FAIL_COND_MSG(p_sample.is_null(), "Parameter p_sample is null.");
	ERR_FAIL_COND_MSG(p_sample->stream.is_null(), "Parameter p_sample->stream is null.");
	ERR_FAIL_COND_MSG(!(p_sample->stream->can_be_sampled()), "Parameter p_stream cannot be sampled.");
	AudioDriver::get_singleton()->register_sample(p_sample);
}

void AudioServer::unregister_sample(const Ref<AudioSample> &p_sample) {
	ERR_FAIL_COND_MSG(p_sample.is_null(), "Parameter p_sample is null.");
	ERR_FAIL_COND_MSG(p_sample->stream.is_null(), "Parameter p_sample->stream is null.");
	AudioDriver::get_singleton()->unregister_sample(p_sample);
}

void AudioServer::_warn_sample_bus_effects(const StringName &p_bus) {
	// Sample playback (the web default) is played by the audio driver, outside this mixer, so bus effects never
	// process it. Say so once per bus, or a reverb that works on desktop and not on the web reads as a bug.
	if (sample_effects_warned_buses.has(p_bus) || sample_effects_clean_buses.has(p_bus)) {
		return;
	}
	int index = MAX(get_bus_index(p_bus), 0); // A bus that does not exist mixes to Master.
	for (int steps = 0; steps < buses.size(); steps++) {
		const Bus *bus = buses[index];
		bool has_effects = false;
		if (!bus->bypass) {
			for (const Bus::Effect &effect : bus->effects) {
				has_effects |= effect.enabled && effect.effect.is_valid();
			}
		}
		if (has_effects) {
			sample_effects_warned_buses.insert(p_bus);
			WARN_PRINT(vformat(R"(Bus "%s" has audio effects, but a sound playing on bus "%s" uses Sample playback, which bypasses every bus effect (reverb, EQ, capture, spectrum analyzer...). Sample playback is the web default ("audio/general/default_playback_type.web"); set "playback_type" to Stream on the players that need the effects. Warned once per bus.)", bus->name, p_bus));
			return;
		}
		if (index == 0) {
			break;
		}
		// The send chain, by AudioServer::_mix_step()'s rules: a missing or earlier target means Master.
		const int send = get_bus_index(bus->send);
		index = send > index ? send : 0;
	}
	sample_effects_clean_buses.insert(p_bus);
}

void AudioServer::start_sample_playback(const Ref<AudioSamplePlayback> &p_playback, bool p_paused) {
	ERR_FAIL_COND_MSG(p_playback.is_null(), "Parameter p_playback is null.");
	_warn_sample_bus_effects(p_playback->bus);
	AudioDriver::get_singleton()->start_sample_playback(p_playback, p_paused);
	sample_playback_list.ordered_insert(p_playback);
}

void AudioServer::stop_sample_playback(const Ref<AudioSamplePlayback> &p_playback) {
	ERR_FAIL_COND_MSG(p_playback.is_null(), "Parameter p_playback is null.");
	if (!sample_playback_list.has(p_playback)) {
		return;
	}
	sample_playback_list.erase(p_playback);
	AudioDriver::get_singleton()->stop_sample_playback(p_playback);
	p_playback->stream_playback->set_sample_playback(nullptr);
	stop_playback_stream(p_playback->stream_playback);
}

void AudioServer::set_sample_playback_pause(const Ref<AudioSamplePlayback> &p_playback, bool p_paused) {
	ERR_FAIL_COND_MSG(p_playback.is_null(), "Parameter p_playback is null.");
	AudioDriver::get_singleton()->set_sample_playback_pause(p_playback, p_paused);
}

void AudioServer::set_sample_playback_looping(const Ref<AudioSamplePlayback> &p_playback, bool p_looping) {
	ERR_FAIL_COND_MSG(p_playback.is_null(), "Parameter p_playback is null.");
	AudioDriver::get_singleton()->set_sample_playback_looping(p_playback, p_looping);
}

bool AudioServer::is_sample_playback_active(const Ref<AudioSamplePlayback> &p_playback) {
	ERR_FAIL_COND_V_MSG(p_playback.is_null(), false, "Parameter p_playback is null.");
	return sample_playback_list.has(p_playback);
}

double AudioServer::get_sample_playback_position(const Ref<AudioSamplePlayback> &p_playback) {
	ERR_FAIL_COND_V_MSG(p_playback.is_null(), false, "Parameter p_playback is null.");
	return AudioDriver::get_singleton()->get_sample_playback_position(p_playback);
}

void AudioServer::update_sample_playback_pitch_scale(const Ref<AudioSamplePlayback> &p_playback, float p_pitch_scale) {
	ERR_FAIL_COND_MSG(p_playback.is_null(), "Parameter p_playback is null.");
	return AudioDriver::get_singleton()->update_sample_playback_pitch_scale(p_playback, p_pitch_scale);
}

void AudioServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bus_count", "amount"), &AudioServer::set_bus_count);
	ClassDB::bind_method(D_METHOD("get_bus_count"), &AudioServer::get_bus_count);

	ClassDB::bind_method(D_METHOD("remove_bus", "index"), &AudioServer::remove_bus);
	ClassDB::bind_method(D_METHOD("add_bus", "at_position"), &AudioServer::add_bus, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("move_bus", "index", "to_index"), &AudioServer::move_bus);

	ClassDB::bind_method(D_METHOD("set_bus_name", "bus_idx", "name"), &AudioServer::set_bus_name);
	ClassDB::bind_method(D_METHOD("get_bus_name", "bus_idx"), &AudioServer::get_bus_name);
	ClassDB::bind_method(D_METHOD("get_bus_index", "bus_name"), &AudioServer::get_bus_index);

	ClassDB::bind_method(D_METHOD("get_bus_channels", "bus_idx"), &AudioServer::get_bus_channels);

	ClassDB::bind_method(D_METHOD("set_bus_volume_db", "bus_idx", "volume_db"), &AudioServer::set_bus_volume_db);
	ClassDB::bind_method(D_METHOD("get_bus_volume_db", "bus_idx"), &AudioServer::get_bus_volume_db);

	ClassDB::bind_method(D_METHOD("set_bus_volume_linear", "bus_idx", "volume_linear"), &AudioServer::set_bus_volume_linear);
	ClassDB::bind_method(D_METHOD("get_bus_volume_linear", "bus_idx"), &AudioServer::get_bus_volume_linear);

	ClassDB::bind_method(D_METHOD("set_bus_send", "bus_idx", "send"), &AudioServer::set_bus_send);
	ClassDB::bind_method(D_METHOD("get_bus_send", "bus_idx"), &AudioServer::get_bus_send);

	ClassDB::bind_method(D_METHOD("set_bus_solo", "bus_idx", "enable"), &AudioServer::set_bus_solo);
	ClassDB::bind_method(D_METHOD("is_bus_solo", "bus_idx"), &AudioServer::is_bus_solo);

	ClassDB::bind_method(D_METHOD("set_bus_mute", "bus_idx", "enable"), &AudioServer::set_bus_mute);
	ClassDB::bind_method(D_METHOD("is_bus_mute", "bus_idx"), &AudioServer::is_bus_mute);

	ClassDB::bind_method(D_METHOD("set_bus_bypass_effects", "bus_idx", "enable"), &AudioServer::set_bus_bypass_effects);
	ClassDB::bind_method(D_METHOD("is_bus_bypassing_effects", "bus_idx"), &AudioServer::is_bus_bypassing_effects);

	ClassDB::bind_method(D_METHOD("add_bus_effect", "bus_idx", "effect", "at_position"), &AudioServer::add_bus_effect, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("remove_bus_effect", "bus_idx", "effect_idx"), &AudioServer::remove_bus_effect);

	ClassDB::bind_method(D_METHOD("get_bus_effect_count", "bus_idx"), &AudioServer::get_bus_effect_count);
	ClassDB::bind_method(D_METHOD("get_bus_effect", "bus_idx", "effect_idx"), &AudioServer::get_bus_effect);
	ClassDB::bind_method(D_METHOD("get_bus_effect_instance", "bus_idx", "effect_idx", "channel"), &AudioServer::get_bus_effect_instance, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("swap_bus_effects", "bus_idx", "effect_idx", "by_effect_idx"), &AudioServer::swap_bus_effects);

	ClassDB::bind_method(D_METHOD("set_bus_effect_enabled", "bus_idx", "effect_idx", "enabled"), &AudioServer::set_bus_effect_enabled);
	ClassDB::bind_method(D_METHOD("is_bus_effect_enabled", "bus_idx", "effect_idx"), &AudioServer::is_bus_effect_enabled);

	ClassDB::bind_method(D_METHOD("get_bus_peak_volume_left_db", "bus_idx", "channel"), &AudioServer::get_bus_peak_volume_left_db);
	ClassDB::bind_method(D_METHOD("get_bus_peak_volume_right_db", "bus_idx", "channel"), &AudioServer::get_bus_peak_volume_right_db);

	ClassDB::bind_method(D_METHOD("set_playback_speed_scale", "scale"), &AudioServer::set_playback_speed_scale);
	ClassDB::bind_method(D_METHOD("get_playback_speed_scale"), &AudioServer::get_playback_speed_scale);

	ClassDB::bind_method(D_METHOD("lock"), &AudioServer::lock);
	ClassDB::bind_method(D_METHOD("unlock"), &AudioServer::unlock);

	ClassDB::bind_method(D_METHOD("get_speaker_mode"), &AudioServer::get_speaker_mode);
	ClassDB::bind_method(D_METHOD("get_mix_rate"), &AudioServer::get_mix_rate);
	ClassDB::bind_method(D_METHOD("get_input_mix_rate"), &AudioServer::get_input_mix_rate);

	ClassDB::bind_method(D_METHOD("get_driver_name"), &AudioServer::get_driver_name);

	ClassDB::bind_method(D_METHOD("get_output_device_list"), &AudioServer::get_output_device_list);
	ClassDB::bind_method(D_METHOD("get_output_device"), &AudioServer::get_output_device);
	ClassDB::bind_method(D_METHOD("set_output_device", "name"), &AudioServer::set_output_device);

	ClassDB::bind_method(D_METHOD("get_time_to_next_mix"), &AudioServer::get_time_to_next_mix);
	ClassDB::bind_method(D_METHOD("get_time_since_last_mix"), &AudioServer::get_time_since_last_mix);
	ClassDB::bind_method(D_METHOD("get_output_latency"), &AudioServer::get_output_latency);

	ClassDB::bind_method(D_METHOD("get_input_device_list"), &AudioServer::get_input_device_list);
	ClassDB::bind_method(D_METHOD("get_input_device"), &AudioServer::get_input_device);
	ClassDB::bind_method(D_METHOD("set_input_device", "name"), &AudioServer::set_input_device);
	ClassDB::bind_method(D_METHOD("set_input_device_active", "active"), &AudioServer::set_input_device_active);
	ClassDB::bind_method(D_METHOD("get_input_frames_available"), &AudioServer::get_input_frames_available);
	ClassDB::bind_method(D_METHOD("get_input_buffer_length_frames"), &AudioServer::get_input_buffer_length_frames);
	ClassDB::bind_method(D_METHOD("get_input_frames", "frames"), &AudioServer::get_input_frames);

	ClassDB::bind_method(D_METHOD("set_bus_layout", "bus_layout"), &AudioServer::set_bus_layout);
	ClassDB::bind_method(D_METHOD("generate_bus_layout"), &AudioServer::generate_bus_layout);

	ClassDB::bind_method(D_METHOD("set_enable_tagging_used_audio_streams", "enable"), &AudioServer::set_enable_tagging_used_audio_streams);

	ClassDB::bind_method(D_METHOD("set_hrtf_enabled", "enabled"), &AudioServer::set_hrtf_enabled);
	ClassDB::bind_method(D_METHOD("is_hrtf_enabled"), &AudioServer::is_hrtf_enabled);
	ClassDB::bind_method(D_METHOD("set_hrtf_quality", "quality"), &AudioServer::set_hrtf_quality);
	ClassDB::bind_method(D_METHOD("get_hrtf_quality"), &AudioServer::get_hrtf_quality);
	ClassDB::bind_method(D_METHOD("is_hrtf_supported"), &AudioServer::is_hrtf_supported);
	ClassDB::bind_method(D_METHOD("is_hrtf_active"), &AudioServer::is_hrtf_active);

	ClassDB::bind_method(D_METHOD("set_occlusion_enabled", "enabled"), &AudioServer::set_occlusion_enabled);
	ClassDB::bind_method(D_METHOD("is_occlusion_enabled"), &AudioServer::is_occlusion_enabled);
	ClassDB::bind_method(D_METHOD("set_occlusion_quality", "quality"), &AudioServer::set_occlusion_quality);
	ClassDB::bind_method(D_METHOD("get_occlusion_quality"), &AudioServer::get_occlusion_quality);
	ClassDB::bind_method(D_METHOD("is_occlusion_supported"), &AudioServer::is_occlusion_supported);
	ClassDB::bind_method(D_METHOD("set_early_reflections_enabled", "enabled"), &AudioServer::set_early_reflections_enabled);
	ClassDB::bind_method(D_METHOD("is_early_reflections_enabled"), &AudioServer::is_early_reflections_enabled);
	ClassDB::bind_method(D_METHOD("is_early_reflections_supported"), &AudioServer::is_early_reflections_supported);
	ClassDB::bind_method(D_METHOD("is_early_reflections_active"), &AudioServer::is_early_reflections_active);
	ClassDB::bind_method(D_METHOD("get_early_reflection_stats"), &AudioServer::get_early_reflection_stats);
	ClassDB::bind_method(D_METHOD("set_diffraction_enabled", "enabled"), &AudioServer::set_diffraction_enabled);
	ClassDB::bind_method(D_METHOD("is_diffraction_enabled"), &AudioServer::is_diffraction_enabled);
	ClassDB::bind_method(D_METHOD("is_occlusion_active"), &AudioServer::is_occlusion_active);
	ClassDB::bind_method(D_METHOD("set_occlusion_layer_material", "layer_number", "material"), &AudioServer::set_occlusion_layer_material);
	ClassDB::bind_method(D_METHOD("get_occlusion_layer_material", "layer_number"), &AudioServer::get_occlusion_layer_material);
	ClassDB::bind_method(D_METHOD("set_occlusion_default_material", "material"), &AudioServer::set_occlusion_default_material);
	ClassDB::bind_method(D_METHOD("get_occlusion_default_material"), &AudioServer::get_occlusion_default_material);
	ClassDB::bind_method(D_METHOD("get_occlusion_stats"), &AudioServer::get_occlusion_stats);

	ClassDB::bind_method(D_METHOD("set_reverb_enabled", "enabled"), &AudioServer::set_reverb_enabled);
	ClassDB::bind_method(D_METHOD("is_reverb_enabled"), &AudioServer::is_reverb_enabled);
	ClassDB::bind_method(D_METHOD("set_reverb_per_room", "enabled"), &AudioServer::set_reverb_per_room);
	ClassDB::bind_method(D_METHOD("is_reverb_per_room"), &AudioServer::is_reverb_per_room);
	ClassDB::bind_method(D_METHOD("set_reverb_quality", "quality"), &AudioServer::set_reverb_quality);
	ClassDB::bind_method(D_METHOD("get_reverb_quality"), &AudioServer::get_reverb_quality);
	ClassDB::bind_method(D_METHOD("set_reverb_bus", "bus"), &AudioServer::set_reverb_bus);
	ClassDB::bind_method(D_METHOD("get_reverb_bus"), &AudioServer::get_reverb_bus);
	ClassDB::bind_method(D_METHOD("set_reverb_level_db", "level_db"), &AudioServer::set_reverb_level_db);
	ClassDB::bind_method(D_METHOD("get_reverb_level_db"), &AudioServer::get_reverb_level_db);
	ClassDB::bind_method(D_METHOD("is_reverb_supported"), &AudioServer::is_reverb_supported);
	ClassDB::bind_method(D_METHOD("is_reverb_active"), &AudioServer::is_reverb_active);
	ClassDB::bind_method(D_METHOD("get_reverb_stats"), &AudioServer::get_reverb_stats);
	ClassDB::bind_method(D_METHOD("get_reverb_impulse", "zone"), &AudioServer::get_reverb_impulse, DEFVAL(0));

	ClassDB::bind_method(D_METHOD("is_stream_registered_as_sample", "stream"), &AudioServer::is_stream_registered_as_sample);
	ClassDB::bind_method(D_METHOD("register_stream_as_sample", "stream"), &AudioServer::register_stream_as_sample);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "bus_count"), "set_bus_count", "get_bus_count");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "output_device"), "set_output_device", "get_output_device");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "input_device"), "set_input_device", "get_input_device");
	// The default value may be set to an empty string by the platform-specific audio driver.
	// Override for class reference generation purposes.
	ADD_PROPERTY_DEFAULT("input_device", "Default");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "playback_speed_scale"), "set_playback_speed_scale", "get_playback_speed_scale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "hrtf_enabled"), "set_hrtf_enabled", "is_hrtf_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "hrtf_quality", PROPERTY_HINT_ENUM, "Low,Medium,High"), "set_hrtf_quality", "get_hrtf_quality");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "occlusion_enabled"), "set_occlusion_enabled", "is_occlusion_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "diffraction_enabled"), "set_diffraction_enabled", "is_diffraction_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "early_reflections_enabled"), "set_early_reflections_enabled", "is_early_reflections_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "occlusion_quality", PROPERTY_HINT_ENUM, "Low,Medium,High"), "set_occlusion_quality", "get_occlusion_quality");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "occlusion_default_material", PROPERTY_HINT_RESOURCE_TYPE, "AcousticMaterial"), "set_occlusion_default_material", "get_occlusion_default_material");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "reverb_enabled"), "set_reverb_enabled", "is_reverb_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "reverb_per_room"), "set_reverb_per_room", "is_reverb_per_room");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "reverb_quality", PROPERTY_HINT_ENUM, "Low,Medium,High"), "set_reverb_quality", "get_reverb_quality");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "reverb_bus", PROPERTY_HINT_ENUM_SUGGESTION, "Master"), "set_reverb_bus", "get_reverb_bus");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "reverb_level_db", PROPERTY_HINT_RANGE, "-60,12,0.1,suffix:dB"), "set_reverb_level_db", "get_reverb_level_db");

	ADD_SIGNAL(MethodInfo("bus_layout_changed"));
	ADD_SIGNAL(MethodInfo("bus_renamed", PropertyInfo(Variant::INT, "bus_index"), PropertyInfo(Variant::STRING_NAME, "old_name"), PropertyInfo(Variant::STRING_NAME, "new_name")));

	BIND_ENUM_CONSTANT(AuSE::SPEAKER_MODE_STEREO);
	BIND_ENUM_CONSTANT(AuSE::SPEAKER_SURROUND_31);
	BIND_ENUM_CONSTANT(AuSE::SPEAKER_SURROUND_51);
	BIND_ENUM_CONSTANT(AuSE::SPEAKER_SURROUND_71);

	BIND_ENUM_CONSTANT(AuSE::PLAYBACK_TYPE_DEFAULT);
	BIND_ENUM_CONSTANT(AuSE::PLAYBACK_TYPE_STREAM);
	BIND_ENUM_CONSTANT(AuSE::PLAYBACK_TYPE_SAMPLE);
	BIND_ENUM_CONSTANT(AuSE::PLAYBACK_TYPE_MAX);

	BIND_ENUM_CONSTANT(AuSE::HRTF_QUALITY_LOW);
	BIND_ENUM_CONSTANT(AuSE::HRTF_QUALITY_MEDIUM);
	BIND_ENUM_CONSTANT(AuSE::HRTF_QUALITY_HIGH);

	BIND_ENUM_CONSTANT(AuSE::OCCLUSION_QUALITY_LOW);
	BIND_ENUM_CONSTANT(AuSE::OCCLUSION_QUALITY_MEDIUM);
	BIND_ENUM_CONSTANT(AuSE::OCCLUSION_QUALITY_HIGH);

	BIND_ENUM_CONSTANT(AuSE::REVERB_QUALITY_LOW);
	BIND_ENUM_CONSTANT(AuSE::REVERB_QUALITY_MEDIUM);
	BIND_ENUM_CONSTANT(AuSE::REVERB_QUALITY_HIGH);
}

AudioServer::AudioServer() {
	singleton = this;
}

AudioServer::~AudioServer() {
	// Cleanup resources while we still have an active AudioServer singleton,
	// for resources that depend on the singleton still existing.
	_cleanup_lists();

	singleton = nullptr;
}
