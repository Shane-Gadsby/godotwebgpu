/**************************************************************************/
/*  audio_driver_web.h                                                    */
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

#include "godot_js.h"

#include "core/object/object_id.h"
#include "core/os/mutex.h"
#include "core/os/thread.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_hrtf.h"

class AudioDriverWeb : public AudioDriver {
private:
	struct AudioContext {
		bool inited = false;
		float output_latency = 0.0;
		int state = -1;
		int channel_count = 0;
		int mix_rate = 0;
	};
	static AudioContext audio_context;

	float *output_rb = nullptr;
	float *input_rb = nullptr;

	int buffer_length = 0;
	int mix_rate = 0;
	int channel_count = 0;

	// The JS side knows sample streams and playbacks by small integer handles: an ObjectID is 64 bits, and making it
	// a string for every call cost more than the calls themselves, as the volume and pitch updates come every frame.
	struct SamplePlayback {
		int32_t id = 0;
		// What JS was last given, so that the per-frame updates only cross into JS when something changed.
		float pitch_scale = 1.0;
		float highshelf_gain = 0.0;
		float highshelf_cutoff_hz = 0.0;
		bool hrtf_enabled = false;
		Vector3 hrtf_direction;
		float occlusion_gain = 1.0;
		float occlusion_cutoff_hz = 0.0;
		float occlusion_low_gain = 1.0;
		AudioReflections::Taps reflections;
		int reflection_bus = 0;
		float reverb_send = 0.0;
		int reverb_zone = 0;
		float reverb_listener_send = 0.0;
		int reverb_bus = 0;
		LocalVector<int32_t> buses;
		LocalVector<float> volumes; // AuSC::MAX_CHANNELS_PER_BUS * 2 per bus.
	};
	struct SampleStream {
		int32_t id = 0;
		bool changed = false; // The AudioStream changed since it was rendered (loop settings, data): render again.
	};
	HashMap<ObjectID, SampleStream> sample_streams;
	HashMap<ObjectID, SamplePlayback> sample_playbacks;
	HashMap<int32_t, ObjectID> sample_playback_objects;
	int32_t last_sample_id = 0;
	Ref<AudioHRTFSet> hrtf_set;
	static constexpr double LONG_SAMPLE_SECONDS = 30.0; // register_sample() warns about longer streams.
	uint32_t sample_starts_since_sweep = 0;

	int32_t _new_sample_id();
	void _forget_sample_playback(ObjectID p_playback);
	void _sweep_sample_streams();
	static void _sample_stream_changed(ObjectID p_stream);

	WASM_EXPORT static void _state_change_callback(int p_state);
	WASM_EXPORT static void _latency_update_callback(float p_latency);
	WASM_EXPORT static void _sample_playback_finished_callback(int p_playback_id);

	static AudioDriverWeb *singleton; // The driver that was initialized.

protected:
	void _audio_driver_process(int p_from = 0, int p_samples = 0);
	void _audio_driver_capture(int p_from = 0, int p_samples = 0);
	float *get_output_rb() const { return output_rb; }
	float *get_input_rb() const { return input_rb; }

	virtual Error create(int &p_buffer_samples, int p_channels) = 0;
	virtual void start(float *p_out_buf, int p_out_buf_size, float *p_in_buf, int p_in_buf_size) = 0;
	virtual void finish_driver() {}

public:
	static bool is_available();

	virtual Error init() final;
	virtual void start() final;
	virtual void finish() final;

	virtual int get_mix_rate() const override;
	virtual SpeakerMode get_speaker_mode() const override;
	virtual float get_latency() override;

	virtual Error input_start() override;
	virtual Error input_stop() override;

	static void resume();

	// Samples.
	virtual bool is_stream_registered_as_sample(const Ref<AudioStream> &p_stream) const override;
	virtual void register_sample(const Ref<AudioSample> &p_sample) override;
	virtual void unregister_sample(const Ref<AudioSample> &p_sample) override;
	virtual void start_sample_playback(const Ref<AudioSamplePlayback> &p_playback, bool p_paused = false) override;
	virtual void stop_sample_playback(const Ref<AudioSamplePlayback> &p_playback) override;
	virtual void set_sample_playback_pause(const Ref<AudioSamplePlayback> &p_playback, bool p_paused) override;
	virtual void set_sample_playback_looping(const Ref<AudioSamplePlayback> &p_playback, bool p_looping) override;
	virtual bool is_sample_playback_active(const Ref<AudioSamplePlayback> &p_playback) override;
	virtual double get_sample_playback_position(const Ref<AudioSamplePlayback> &p_playback) override;
	virtual void update_sample_playback_pitch_scale(const Ref<AudioSamplePlayback> &p_playback, float p_pitch_scale = 0.0f) override;
	virtual void set_sample_playback_bus_volumes_linear(const Ref<AudioSamplePlayback> &p_playback, const HashMap<StringName, Vector<AudioFrame>> &p_bus_volumes) override;
	virtual void set_sample_playback_highshelf_params(const Ref<AudioSamplePlayback> &p_playback, float p_gain, float p_attenuation_cutoff_hz) override;
	virtual bool is_hrtf_supported() const override;
	virtual void set_sample_hrtf_set(const Ref<AudioHRTFSet> &p_set) override;
	virtual void set_sample_hrtf_quality(AuSE::HRTFQuality p_quality) override;
	virtual void set_sample_playback_hrtf(const Ref<AudioSamplePlayback> &p_playback, bool p_enabled, const Vector3 &p_direction) override;
	virtual void set_sample_playback_occlusion(const Ref<AudioSamplePlayback> &p_playback, float p_gain, float p_cutoff_hz, float p_low_gain) override;
	virtual void set_sample_playback_reflections(const Ref<AudioSamplePlayback> &p_playback, const AudioReflections::Taps &p_taps, int p_bus) override;
	virtual bool is_reverb_supported() const override;
	virtual void set_sample_reverb_impulse(const Ref<AudioReverbImpulse> &p_impulse, int p_zone) override;
	virtual void set_sample_reverb_level(float p_level) override;
	virtual void set_sample_reverb_bus(int p_bus) override;
	virtual void set_sample_playback_reverb_send(const Ref<AudioSamplePlayback> &p_playback, float p_send, int p_zone, float p_listener_send, int p_bus) override;

	virtual void set_sample_bus_count(int p_count) override;
	virtual void remove_sample_bus(int p_index) override;
	virtual void add_sample_bus(int p_at_pos = -1) override;
	virtual void move_sample_bus(int p_bus, int p_to_pos) override;
	virtual void set_sample_bus_send(int p_bus, const StringName &p_send) override;
	virtual void set_sample_bus_volume_db(int p_bus, float p_volume_db) override;
	virtual void set_sample_bus_solo(int p_bus, bool p_enable) override;
	virtual void set_sample_bus_mute(int p_bus, bool p_enable) override;

	AudioDriverWeb() {}
};

#ifdef THREADS_ENABLED
class AudioDriverWorklet : public AudioDriverWeb {
private:
	enum {
		STATE_LOCK,
		STATE_PROCESS,
		STATE_SAMPLES_IN,
		STATE_SAMPLES_OUT,
		STATE_MAX,
	};
	Mutex mutex;
	Thread thread;
	bool quit = false;
	int32_t state[STATE_MAX] = { 0 };

	static void _audio_thread_func(void *p_data);

protected:
	virtual Error create(int &p_buffer_size, int p_output_channels) override;
	virtual void start(float *p_out_buf, int p_out_buf_size, float *p_in_buf, int p_in_buf_size) override;
	virtual void finish_driver() override;

public:
	virtual const char *get_name() const override {
		return "AudioWorklet";
	}

	virtual void lock() override;
	virtual void unlock() override;
};

#else

class AudioDriverWorklet : public AudioDriverWeb {
private:
	static void _process_callback(int p_pos, int p_samples);
	static void _capture_callback(int p_pos, int p_samples);

	static AudioDriverWorklet *singleton;

protected:
	virtual Error create(int &p_buffer_size, int p_output_channels) override;
	virtual void start(float *p_out_buf, int p_out_buf_size, float *p_in_buf, int p_in_buf_size) override;

public:
	virtual const char *get_name() const override {
		return "AudioWorklet";
	}

	virtual void lock() override {}
	virtual void unlock() override {}

	static AudioDriverWorklet *get_singleton() { return singleton; }

	AudioDriverWorklet() { singleton = this; }
};

#endif // THREADS_ENABLED

class AudioDriverScriptProcessor : public AudioDriverWeb {
private:
	static void _process_callback();

	static AudioDriverScriptProcessor *singleton;

protected:
	virtual Error create(int &p_buffer_size, int p_output_channels) override;
	virtual void start(float *p_out_buf, int p_out_buf_size, float *p_in_buf, int p_in_buf_size) override;

public:
	virtual const char *get_name() const override { return "ScriptProcessor"; }

	virtual void lock() override {}
	virtual void unlock() override {}

	static AudioDriverScriptProcessor *get_singleton() { return singleton; }

	AudioDriverScriptProcessor() { singleton = this; }
};
