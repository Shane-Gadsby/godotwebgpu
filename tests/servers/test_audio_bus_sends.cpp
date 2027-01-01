/**************************************************************************/
/*  test_audio_bus_sends.cpp                                              */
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

TEST_FORCE_LINK(test_audio_bus_sends)

#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_driver_dummy.h"
#include "servers/audio/audio_server.h"

namespace TestAudioBusSends {

// The level of a looping constant on the mixed output, playing on p_bus.
static float level(const StringName &p_bus) {
	AudioServer *server = AudioServer::get_singleton();
	AudioDriverDummy *driver = AudioDriverDummy::get_dummy_singleton();
	Vector<uint8_t> data;
	data.resize(4096 * 2);
	int16_t *samples = reinterpret_cast<int16_t *>(data.ptrw());
	for (int i = 0; i < 4096; i++) {
		samples[i] = 8192; // A quarter of full scale.
	}
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_data(data);
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate((int)server->get_mix_rate());
	wav->set_loop_mode(AudioStreamWAV::LOOP_FORWARD);
	wav->set_loop_end(4095);

	// Holds the driver's lock, so only this thread mixes.
	server->lock();
	driver->set_use_threads(false);
	Ref<AudioStreamPlayback> playback = wav->instantiate_playback();
	Vector<AudioFrame> volume;
	volume.resize(AuSC::MAX_CHANNELS_PER_BUS);
	volume.fill(AudioFrame(1, 1));
	server->start_playback_stream(playback, p_bus, volume);
	LocalVector<int32_t> buffer;
	buffer.resize(4096 * driver->get_channels());
	driver->mix_audio(4096, buffer.ptr());
	const float result = buffer[2048 * driver->get_channels()] / 2147483648.0f;
	server->stop_playback_stream(playback);
	driver->mix_audio(4096, buffer.ptr());
	driver->set_use_threads(true);
	server->unlock();
	return result;
}

TEST_CASE("[Audio][AudioBusSends] A soloed bus is heard through the buses it sends to") {
	AudioServer *server = AudioServer::get_singleton();
	for (const char *name : { "Group", "Effects", "Other" }) {
		server->add_bus();
		server->set_bus_name(server->get_bus_count() - 1, name);
	}
	// Effects (2) sends to Group (1), which sends to Master.
	server->set_bus_send(2, SNAME("Group"));
	server->set_bus_volume_db(1, Math::linear_to_db(0.5f));
	CHECK(level(SNAME("Effects")) == doctest::Approx(0.125f).epsilon(0.01));
	server->set_bus_solo(2, true);
	CHECK(level(SNAME("Effects")) == doctest::Approx(0.125f).epsilon(0.01));
	CHECK(level(SNAME("Other")) == doctest::Approx(0.0f));
	server->set_bus_solo(2, false);
}

} // namespace TestAudioBusSends
