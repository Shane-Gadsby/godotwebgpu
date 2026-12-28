/**************************************************************************/
/*  test_audio_reverb_bus.cpp                                             */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_audio_reverb_bus)

#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_driver_dummy.h"
#include "servers/audio/audio_reverb.h"
#include "servers/audio/audio_server.h"

// The path-traced reverb send follows the sound's bus: volume, mute and solo, down to the buses the reverb itself goes
// through. Everything is measured on the mixed output of AudioServer: one looping tone that only reaches the reverb (its
// volume to its bus is 0) through an impulse response of a single sample, so what comes out is the send.

namespace TestAudioReverbBus {

static constexpr int BLOCK = AudioReverb::BLOCK_FRAMES;

class Mixer {
	AudioServer *server = AudioServer::get_singleton();
	AudioDriverDummy *driver = AudioDriverDummy::get_dummy_singleton();
	LocalVector<int32_t> buffer;

public:
	Ref<AudioStreamPlayback> playback;
	float send = 1.0f;

	// Holds the driver's lock for the test's duration, so only mix() mixes.
	Mixer() {
		server->lock();
		driver->set_use_threads(false);

		const int rate = (int)server->get_mix_rate();
		const float delta[BLOCK] = { 1.0f };
		Ref<AudioReverbImpulse> impulse;
		impulse.instantiate();
		impulse->set_samples(rate, delta, delta, BLOCK);
		server->set_reverb_level_db(0.0f);
		server->set_reverb_impulse(impulse);
	}
	~Mixer() {
		if (playback.is_valid()) {
			server->stop_playback_stream(playback);
			mix(4);
		}
		driver->set_use_threads(true);
		server->unlock();
	}

	int add_bus(const String &p_name, const String &p_send = "Master") {
		server->add_bus();
		const int index = server->get_bus_count() - 1;
		server->set_bus_name(index, p_name);
		server->set_bus_send(index, p_send);
		return index;
	}

	void start(const StringName &p_bus) {
		const int rate = (int)server->get_mix_rate();
		// A tone of 200 whole periods a second, so the loop is seamless.
		Vector<uint8_t> data;
		data.resize((rate + 1) * 2); // One past the loop, for the mixer's interpolation.
		int16_t *samples = reinterpret_cast<int16_t *>(data.ptrw());
		for (int i = 0; i <= rate; i++) {
			samples[i] = (int16_t)(8000.0 * Math::sin(Math::TAU * 200.0 * i / rate));
		}
		Ref<AudioStreamWAV> wav;
		wav.instantiate();
		wav->set_data(data);
		wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
		wav->set_mix_rate(rate);
		wav->set_loop_mode(AudioStreamWAV::LOOP_FORWARD);
		wav->set_loop_end(rate);

		playback = wav->instantiate_playback();
		Vector<AudioFrame> silent;
		silent.resize(AuSC::MAX_CHANNELS_PER_BUS);
		silent.fill(AudioFrame(0, 0));
		server->start_playback_stream(playback, p_bus, silent);
		server->set_playback_reverb_send(playback, send, 0, 0.0f, p_bus);
	}

	// The left channel of p_blocks mix blocks.
	LocalVector<float> mix(int p_blocks) {
		buffer.resize(p_blocks * BLOCK * driver->get_channels());
		driver->mix_audio(p_blocks * BLOCK, buffer.ptr());
		LocalVector<float> left;
		left.resize(p_blocks * BLOCK);
		for (int i = 0; i < p_blocks * BLOCK; i++) {
			left[i] = buffer[i * driver->get_channels()] / 2147483648.0f;
		}
		return left;
	}

	// The level once whatever was changed has settled and the convolver's fade in has ended.
	float level() {
		mix(120);
		const LocalVector<float> out = mix(40);
		double sum = 0.0;
		for (const float v : out) {
			sum += (double)v * v;
		}
		return (float)Math::sqrt(sum / out.size());
	}
};

static float largest_step(const LocalVector<float> &p_samples) {
	float worst = 0.0f;
	for (uint32_t i = 1; i < p_samples.size(); i++) {
		worst = MAX(worst, Math::abs(p_samples[i] - p_samples[i - 1]));
	}
	return worst;
}

TEST_CASE("[Audio][AudioReverbBus] The send follows the volume, mute and solo of the sound's bus chain") {
	Mixer mixer;
	AudioServer *server = AudioServer::get_singleton();
	const int group = mixer.add_bus("Group");
	const int effects = mixer.add_bus("Effects", "Group");
	const int other = mixer.add_bus("Other");
	mixer.start(SNAME("Effects"));
	const float full = mixer.level();
	REQUIRE(full > 0.05f);
	const float half_db = Math::linear_to_db(0.5f);

	server->set_bus_volume_db(effects, half_db);
	CHECK(mixer.level() == doctest::Approx(full * 0.5f).epsilon(0.02));
	server->set_bus_volume_db(group, half_db);
	CHECK(mixer.level() == doctest::Approx(full * 0.25f).epsilon(0.02));
	server->set_bus_volume_db(effects, 0.0f);
	server->set_bus_volume_db(group, 0.0f);

	// A volume slider at zero anywhere up the chain.
	server->set_bus_volume_linear(group, 0.0f);
	CHECK(mixer.level() < full * 1e-4f);
	server->set_bus_volume_linear(group, 1.0f);

	server->set_bus_mute(effects, true);
	CHECK(mixer.level() < full * 1e-4f);
	server->set_bus_mute(effects, false);
	server->set_bus_mute(group, true);
	CHECK(mixer.level() < full * 1e-4f);
	server->set_bus_mute(group, false);
	CHECK(mixer.level() == doctest::Approx(full).epsilon(0.02));

	server->set_bus_solo(other, true);
	CHECK(mixer.level() < full * 1e-4f);
	server->set_bus_solo(other, false);
	// Soloed itself, a mute is ignored, as it is for the dry sound. (The bus sends straight to Master here: AudioServer
	// marks only Master when the soloed bus sends to another one, so a solo down a longer chain silences the dry sound too.)
	server->set_bus_send(effects, SNAME("Master"));
	server->set_bus_solo(effects, true);
	server->set_bus_mute(effects, true);
	CHECK(mixer.level() == doctest::Approx(full).epsilon(0.02));
}

TEST_CASE("[Audio][AudioReverbBus] A bus the reverb goes through applies its volume once") {
	Mixer mixer;
	AudioServer *server = AudioServer::get_singleton();
	const int group = mixer.add_bus("Group");
	mixer.add_bus("Effects", "Group");
	const int wet = mixer.add_bus("Wet", "Group");
	mixer.start(SNAME("Effects"));
	const float full = mixer.level();
	REQUIRE(full > 0.05f);
	const float half_db = Math::linear_to_db(0.5f);

	// The reverb on Master: Master's volume is on the wet signal there.
	server->set_bus_volume_db(0, half_db);
	CHECK(mixer.level() == doctest::Approx(full * 0.5f).epsilon(0.02));
	server->set_bus_volume_db(0, 0.0f);

	// The reverb on a bus that shares "Group" with the sound.
	server->set_reverb_bus(SNAME("Wet"));
	server->set_bus_volume_db(group, half_db);
	CHECK(mixer.level() == doctest::Approx(full * 0.5f).epsilon(0.02));
	server->set_bus_volume_db(group, 0.0f);
	// The reverb bus's own volume still applies.
	server->set_bus_volume_db(wet, half_db);
	CHECK(mixer.level() == doctest::Approx(full * 0.5f).epsilon(0.02));
	server->set_reverb_bus(SNAME("Master"));
}

TEST_CASE("[Audio][AudioReverbBus] Bus volume changes reach the send without a click") {
	Mixer mixer;
	AudioServer *server = AudioServer::get_singleton();
	const int effects = mixer.add_bus("Effects");
	// A first sound, so that the convolver has faded in and does not hide a jump.
	mixer.start(SNAME("Master"));
	mixer.mix(120);
	server->stop_playback_stream(mixer.playback);
	mixer.mix(8);
	// Muted from the start: unmuting has to ramp the send up as well.
	server->set_bus_mute(effects, true);
	mixer.start(SNAME("Effects"));
	mixer.mix(120);
	server->set_bus_mute(effects, false);
	const LocalVector<float> unmute = mixer.mix(8);
	mixer.mix(40);
	const LocalVector<float> steady = mixer.mix(8);
	server->set_bus_mute(effects, true);
	const LocalVector<float> mute = mixer.mix(8);

	const float step = largest_step(steady);
	// (A sine of this size at 200 Hz moves less than 0.03 of it between two samples.)
	REQUIRE(step > 0.0f);
	REQUIRE(step < 0.01f);
	// The tone's own steepest step is the most the output may move between two samples.
	CHECK(largest_step(unmute) <= step * 1.05f);
	CHECK(largest_step(mute) <= step * 1.05f);
	// And it ramps: the first sample is far below the tone's level, not a jump to it.
	CHECK(Math::abs(unmute[0]) < step);
	MESSAGE("largest steps: unmute " << largest_step(unmute) << ", mute " << largest_step(mute) << ", the tone's own " << step);
}

} // namespace TestAudioReverbBus
