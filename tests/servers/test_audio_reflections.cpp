/**************************************************************************/
/*  test_audio_reflections.cpp                                            */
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

TEST_FORCE_LINK(test_audio_reflections)

#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/templates/local_vector.h"
#include "servers/audio/audio_reflections.h"

namespace TestAudioReflections {

// A closed room, and an optional flat panel inside it (a horizontal rectangle at a height).
struct Room {
	Vector3 min = Vector3(-3, 0, -2.5f);
	Vector3 max = Vector3(3, 3, 2.5f);
	float absorption = 0.19f;
	bool panel = false;
	float panel_height = 0.3f;
	Rect2 panel_area;

	bool cast(const Vector3 &p_from, const Vector3 &p_direction, float p_max_distance, AudioReverb::Hit &r_hit) const {
		float best = Math::INF;
		Vector3 normal;
		for (int axis = 0; axis < 3; axis++) {
			if (Math::abs(p_direction[axis]) < 1e-9f) {
				continue;
			}
			const float target = p_direction[axis] > 0 ? max[axis] : min[axis];
			const float t = (target - p_from[axis]) / p_direction[axis];
			if (t > 0 && t < best) {
				best = t;
				normal = Vector3();
				normal[axis] = p_direction[axis] > 0 ? -1.0f : 1.0f;
			}
		}
		if (panel && Math::abs(p_direction.y) > 1e-9f) {
			const float t = (panel_height - p_from.y) / p_direction.y;
			const Vector3 at = p_from + p_direction * t;
			if (t > 1e-4f && t < best && panel_area.has_point(Vector2(at.x, at.z))) {
				best = t;
				normal = Vector3(0, p_direction.y > 0 ? -1.0f : 1.0f, 0);
			}
		}
		if (best > p_max_distance) {
			return false;
		}
		r_hit.position = p_from + p_direction * best;
		r_hit.normal = normal;
		for (int b = 0; b < AudioReverb::BANDS; b++) {
			r_hit.absorption[b] = absorption;
		}
		return true;
	}

	bool visible(const Vector3 &p_from, const Vector3 &p_to) const {
		const float length = p_from.distance_to(p_to);
		AudioReverb::Hit hit;
		return !cast(p_from, (p_to - p_from) / length, length - 1e-3f, hit);
	}
};

static const Vector3 LISTENER(-1.5f, 1.6f, 0.2f);
static const Vector3 SOURCE(1.0f, 1.2f, -0.7f);

static const AudioReflections::Reflection *find_plane(const AudioReflections::Slots &p_slots, const Vector3 &p_normal) {
	for (int i = 0; i < AudioReflections::MAX_TAPS; i++) {
		if (p_slots.active[i] && p_slots.reflections[i].surface.normal.dot(p_normal) > 0.99f) {
			return &p_slots.reflections[i];
		}
	}
	return nullptr;
}

TEST_CASE("[AudioReflections] A closed room's six walls are found and give their mirror images") {
	Room room;
	LocalVector<AudioReflections::Surface> surfaces;
	AudioReflections::find_surfaces(room, LISTENER, surfaces);
	CHECK(surfaces.size() == 6);

	AudioReflections::Slots slots;
	AudioReflections::update_slots(room, surfaces, LISTENER, SOURCE, slots);
	int count = 0;
	for (int i = 0; i < AudioReflections::MAX_TAPS; i++) {
		count += slots.active[i] ? 1 : 0;
	}
	CHECK(count == 6);
	const AudioReflections::Reflection *floor_echo = find_plane(slots, Vector3(0, 1, 0));
	REQUIRE(floor_echo);
	const Vector3 image(SOURCE.x, -SOURCE.y, SOURCE.z);
	CHECK(floor_echo->image.distance_to(image) < 1e-4f);
	const float path = LISTENER.distance_to(image);
	const float direct = LISTENER.distance_to(SOURCE);
	CHECK(floor_echo->delay == doctest::Approx((path - direct) / 343.0f));
	// sqrt(1 - 0.19) = 0.9, over the longer way's spreading.
	CHECK(floor_echo->gain == doctest::Approx(0.9f * direct / path));
	CHECK(floor_echo->point.y == doctest::Approx(0.0f));
	// Where it bounces: the path by it is the path to the image.
	CHECK(LISTENER.distance_to(floor_echo->point) + floor_echo->point.distance_to(SOURCE) == doctest::Approx(path));
}

TEST_CASE("[AudioReflections] An echo whose bounce is covered or missing is left out") {
	Room room;
	LocalVector<AudioReflections::Surface> surfaces;
	AudioReflections::find_surfaces(room, LISTENER, surfaces);
	AudioReflections::Slots slots;
	AudioReflections::update_slots(room, surfaces, LISTENER, SOURCE, slots);
	REQUIRE(find_plane(slots, Vector3(0, 1, 0)));
	const Vector3 bounce = find_plane(slots, Vector3(0, 1, 0))->point;

	// A small rug-sized panel above the floor's bounce point: the floor gives no echo there any more.
	room.panel = true;
	room.panel_area = Rect2(bounce.x - 0.3f, bounce.z - 0.3f, 0.6f, 0.6f);
	AudioReflections::Slots covered;
	AudioReflections::update_slots(room, surfaces, LISTENER, SOURCE, covered);
	const AudioReflections::Reflection *low = find_plane(covered, Vector3(0, 1, 0));
	// (The panel's own top gives one instead, when the probe or a slot knows its plane; here neither does.)
	CHECK(low == nullptr);

	// A plane that is not there: the bounce point is on no surface.
	AudioReflections::Surface ghost;
	ghost.normal = Vector3(1, 0, 0);
	ghost.distance = -2.0f;
	AudioReflections::Reflection reflection;
	room.panel = false;
	CHECK_FALSE(AudioReflections::reflect(room, ghost, LISTENER, SOURCE, reflection));
}

TEST_CASE("[AudioReflections] A tap keeps its surface, and one that lost its surface is silent for an update") {
	Room room;
	LocalVector<AudioReflections::Surface> surfaces;
	AudioReflections::find_surfaces(room, LISTENER, surfaces);
	AudioReflections::Slots slots;
	AudioReflections::update_slots(room, surfaces, LISTENER, SOURCE, slots);
	Vector3 normals[AudioReflections::MAX_TAPS];
	for (int i = 0; i < AudioReflections::MAX_TAPS; i++) {
		normals[i] = slots.reflections[i].surface.normal;
	}
	// A step: the same surfaces in the same taps, even though the loudest order may change.
	AudioReflections::update_slots(room, surfaces, LISTENER + Vector3(1.0f, 0, 0.8f), SOURCE, slots);
	for (int i = 0; i < AudioReflections::MAX_TAPS; i++) {
		REQUIRE(slots.active[i]);
		CHECK(slots.reflections[i].surface.normal == normals[i]);
	}
	// The floor's bounce is covered: its tap goes quiet, and takes nothing else in the same update.
	int floor_tap = -1;
	for (int i = 0; i < AudioReflections::MAX_TAPS; i++) {
		if (normals[i] == Vector3(0, 1, 0)) {
			floor_tap = i;
		}
	}
	REQUIRE(floor_tap >= 0);
	const Vector3 bounce = slots.reflections[floor_tap].point;
	room.panel = true;
	room.panel_area = Rect2(bounce.x - 0.3f, bounce.z - 0.3f, 0.6f, 0.6f);
	AudioReflections::update_slots(room, surfaces, LISTENER + Vector3(1.0f, 0, 0.8f), SOURCE, slots);
	CHECK_FALSE(slots.active[floor_tap]);
}

TEST_CASE("[AudioReflections] The delay line plays each tap at its delay and volume") {
	constexpr int RATE = 48000;
	constexpr int BLOCK = 512;
	AudioReflectionDelayLine line;
	line.init(RATE);
	AudioReflections::Taps taps;
	taps.delay[0] = 0.02f; // 960 frames.
	taps.volume[0][0] = AudioFrame(0.5f, 0.25f);
	LocalVector<AudioFrame> out;
	out.resize(BLOCK * 8);
	for (AudioFrame &frame : out) {
		frame = AudioFrame(0, 0);
	}
	for (int b = 0; b < 8; b++) {
		AudioFrame in[BLOCK];
		for (int i = 0; i < BLOCK; i++) {
			// A click once the tap's volume has settled.
			in[i] = (b == 3 && i == 10) ? AudioFrame(1.0f, 0.5f) : AudioFrame(0, 0);
		}
		AudioFrame *outputs[1] = { out.ptr() + b * BLOCK };
		line.process(in, BLOCK, taps, 1, outputs);
	}
	const int at = 3 * BLOCK + 10 + 960;
	// The mono mix, 0.75, at the tap's volume.
	CHECK(out[at].left == doctest::Approx(0.375f).epsilon(0.001));
	CHECK(out[at].right == doctest::Approx(0.1875f).epsilon(0.001));
	CHECK(out[at - 1].left == doctest::Approx(0.0f));
	CHECK(out[at + 1].left == doctest::Approx(0.0f));
	CHECK(line.is_sounding());
	// Let go: it fades out and stops costing anything.
	taps.volume[0][0] = AudioFrame(0, 0);
	AudioFrame silence[BLOCK] = {};
	AudioFrame *outputs[1] = { out.ptr() };
	for (int b = 0; b < 4; b++) {
		line.process(silence, BLOCK, taps, 1, outputs);
	}
	CHECK_FALSE(line.is_sounding());
}

TEST_CASE("[AudioReflections] The reference run for the web driver") {
	constexpr int RATE = 48000;
	constexpr int BLOCK = 512;
	constexpr int BLOCKS = 40;
	LocalVector<AudioFrame> in;
	LocalVector<AudioFrame> out;
	in.resize(BLOCKS * BLOCK);
	out.resize(BLOCKS * BLOCK);
	uint32_t seed = 3;
	for (int i = 0; i < BLOCKS * BLOCK; i++) {
		seed = seed * 1664525u + 1013904223u;
		const float v = ((float)(seed >> 8) / 8388608.0f - 1.0f) * 0.4f;
		in[i] = AudioFrame(v, v);
		out[i] = AudioFrame(0, 0);
	}
	// Per block and tap: delay, left, right. Two taps from the start, one moving, one let go and taken up again.
	float steps[BLOCKS][2][3];
	for (int b = 0; b < BLOCKS; b++) {
		const float first[3] = { b < 16 ? 0.01f : 0.012f, 0.5f, 0.3f };
		float second[3] = { 0.0235f, 0.2f, 0.4f };
		if (b >= 24 && b < 32) {
			second[1] = second[2] = 0.0f;
		} else if (b >= 32) {
			second[0] = 0.006f;
			second[1] = 0.35f;
		}
		for (int k = 0; k < 3; k++) {
			steps[b][0][k] = first[k];
			steps[b][1][k] = second[k];
		}
	}
	AudioReflectionDelayLine line;
	line.init(RATE);
	for (int b = 0; b < BLOCKS; b++) {
		AudioReflections::Taps taps;
		for (int tap = 0; tap < 2; tap++) {
			taps.delay[tap] = steps[b][tap][0];
			taps.volume[tap][0] = AudioFrame(steps[b][tap][1], steps[b][tap][2]);
		}
		AudioFrame *outputs[1] = { out.ptr() + b * BLOCK };
		line.process(in.ptr() + b * BLOCK, BLOCK, taps, 1, outputs);
	}
	// webgpu_tests/web_audio/reflections_reference.sh writes (GODOT_REFLECTIONS_REFERENCE_WRITE=1) or checks the stored run.
	const String path = OS::get_singleton()->get_environment("GODOT_REFLECTIONS_REFERENCE");
	if (!path.is_empty()) {
		if (OS::get_singleton()->get_environment("GODOT_REFLECTIONS_REFERENCE_WRITE") == "1") {
			Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(f.is_valid());
			const int32_t header[3] = { RATE, BLOCKS, BLOCK };
			f->store_buffer((const uint8_t *)(header), sizeof(header));
			f->store_buffer((const uint8_t *)(steps), sizeof(steps));
			f->store_buffer((const uint8_t *)(in.ptr()), sizeof(AudioFrame) * (BLOCKS * BLOCK));
			f->store_buffer((const uint8_t *)(out.ptr()), sizeof(AudioFrame) * (BLOCKS * BLOCK));
		} else {
			Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
			REQUIRE(f.is_valid());
			f->seek(sizeof(int32_t) * 3 + sizeof(steps) + sizeof(AudioFrame) * BLOCKS * BLOCK);
			LocalVector<AudioFrame> stored;
			stored.resize(BLOCKS * BLOCK);
			REQUIRE(f->get_buffer((uint8_t *)(stored.ptr()), sizeof(AudioFrame) * (BLOCKS * BLOCK)) == sizeof(AudioFrame) * (uint64_t)(BLOCKS * BLOCK));
			float worst = 0.0f;
			for (int i = 0; i < BLOCKS * BLOCK; i++) {
				worst = MAX(worst, MAX(Math::abs(out[i].left - stored[i].left), Math::abs(out[i].right - stored[i].right)));
			}
			CHECK(worst < 1e-5f);
		}
	}
}

} // namespace TestAudioReflections
