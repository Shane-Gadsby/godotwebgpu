/**************************************************************************/
/*  audio_reflections.h                                                   */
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

#include "core/math/vector3.h"
#include "core/templates/local_vector.h"
#include "servers/audio/audio_frame.h"
#include "servers/audio/audio_reverb.h"

// Early reflections of each 3D sound: the first echoes off the walls, floor and ceiling, each a delayed, panned and
// quieter copy of the sound.
//
// First-order image sources: the sound mirrored in a surface's plane is where its echo off that surface seems to come
// from (J. B. Allen and D. A. Berkeley, "Image method for efficiently simulating small-room acoustics", JASA 65 (1979)
// 943-950, for a box; J. Borish, "Extension of the image model to arbitrary polyhedra", JASA 75 (1984) 1827-1836, for
// any surfaces, with the two tests used here: the point the echo bounces at has to lie on the surface, and both legs have
// to be clear).
//
// The surfaces are the planes that a few rays from the listener find (find_surfaces()), so the cost is shared by all the
// sounds. The delay line (AudioReflectionDelayLine) is what AudioServer mixes for Stream playback; the web driver does
// the same with DelayNodes (platform/web/js/libs/library_godot_audio.js): change one, change the other.
namespace AudioReflections {

constexpr float SPEED_OF_SOUND = 343.0f;
constexpr int MAX_TAPS = 6;
constexpr int PROBE_DIRECTIONS = 48;
constexpr int MAX_SURFACES = 24;
constexpr float PROBE_DISTANCE = 30.0f;
// The longest an echo may arrive after the sound itself (34 m further round). Later ones are the reverb's.
constexpr float MAX_DELAY = 0.1f;
// An echo quieter than this next to the sound is left out.
constexpr float MIN_GAIN = 0.03f;
// Two hits are on the same plane when their normals and distances agree this closely.
constexpr float SAME_NORMAL = 0.99f;
constexpr float SAME_PLANE = 0.1f;
// The most channel pairs a volume has (7.1), as AudioSC::MAX_CHANNELS_PER_BUS.
constexpr int CHANNEL_PAIRS = 4;
// How fast a tap's delay follows the sound and the listener, in seconds (a time constant: a little Doppler).
constexpr float DELAY_TIME_CONSTANT = 0.05f;

struct Surface {
	Vector3 normal; // Towards where the probe saw it from.
	float distance = 0.0f; // The plane is normal . x = distance.
	float absorption = 0.0f; // Middle band (energy).

	bool is_same_plane(const Surface &p_other) const {
		return normal.dot(p_other.normal) > SAME_NORMAL && Math::abs(distance - p_other.distance) < SAME_PLANE;
	}
};

struct Reflection {
	Surface surface;
	Vector3 image; // Where the echo seems to come from.
	Vector3 point; // Where it bounces.
	float delay = 0.0f; // Seconds after the sound itself.
	float gain = 0.0f; // Amplitude next to the sound itself: what the surface keeps, over the longer way's spreading.
};

// The planes round a point, from PROBE_DIRECTIONS rays. The scene is AudioReverb::trace_path()'s.
template <class Scene>
void find_surfaces(Scene &p_scene, const Vector3 &p_listener, LocalVector<Surface> &r_surfaces) {
	r_surfaces.clear();
	for (int i = 0; i < PROBE_DIRECTIONS && r_surfaces.size() < MAX_SURFACES; i++) {
		const Vector3 direction = AudioReverb::get_path_direction(i, PROBE_DIRECTIONS);
		AudioReverb::Hit hit;
		if (!p_scene.cast(p_listener, direction, PROBE_DISTANCE, hit)) {
			continue;
		}
		Surface surface;
		surface.normal = hit.normal.dot(direction) > 0.0f ? -hit.normal : hit.normal;
		surface.distance = surface.normal.dot(hit.position);
		surface.absorption = hit.absorption[1];
		bool known = false;
		for (const Surface &other : r_surfaces) {
			if (surface.is_same_plane(other)) {
				known = true;
				break;
			}
		}
		if (!known) {
			r_surfaces.push_back(surface);
		}
	}
}

// The echo of p_source off one plane, when there is one.
template <class Scene>
bool reflect(Scene &p_scene, const Surface &p_surface, const Vector3 &p_listener, const Vector3 &p_source, Reflection &r_reflection) {
	const Vector3 &n = p_surface.normal;
	const float listener_height = n.dot(p_listener) - p_surface.distance;
	const float source_height = n.dot(p_source) - p_surface.distance;
	if (listener_height < 0.02f || source_height < 0.02f) {
		return false; // One of them is behind the surface, or on it.
	}
	const Vector3 image = p_source - n * (2.0f * source_height);
	const float path = p_listener.distance_to(image);
	const float direct = p_listener.distance_to(p_source);
	const float delay = (path - direct) / SPEED_OF_SOUND;
	// Spreading alone: what the echo keeps of the sound's level for having gone further.
	const float spreading = MAX(direct, 0.5f) / MAX(path, 0.5f);
	const float gain = Math::sqrt(1.0f - CLAMP(p_surface.absorption, 0.0f, 1.0f)) * MIN(spreading, 1.0f);
	if (delay > MAX_DELAY || gain < MIN_GAIN) {
		return false;
	}
	const Vector3 point = p_listener.lerp(image, listener_height / (listener_height + source_height));
	// The point has to be on the surface itself (and seen from the listener): a ray to it, a little past it, lands there.
	const Vector3 to_point = point - p_listener;
	const float to_point_length = to_point.length();
	if (to_point_length < 0.05f) {
		return false;
	}
	AudioReverb::Hit hit;
	if (!p_scene.cast(p_listener, to_point / to_point_length, to_point_length + SAME_PLANE, hit) ||
			hit.position.distance_to(point) > SAME_PLANE || Math::abs(hit.normal.dot(n)) < SAME_NORMAL) {
		return false;
	}
	if (!p_scene.visible(point + n * AudioReverb::SURFACE_OFFSET, p_source)) {
		return false;
	}
	r_reflection.surface = p_surface;
	// The material is the one at the point, not wherever the probe first found the plane.
	r_reflection.surface.absorption = hit.absorption[1];
	r_reflection.image = image;
	r_reflection.point = point;
	r_reflection.delay = delay;
	r_reflection.gain = Math::sqrt(1.0f - CLAMP(hit.absorption[1], 0.0f, 1.0f)) * MIN(spreading, 1.0f);
	return true;
}

// The slots of one sound's taps. A slot keeps its surface for as long as that surface gives an echo; one that loses it is
// silent for an update before another surface takes it, so that a tap's delay never jumps while it can be heard.
struct Slots {
	Reflection reflections[MAX_TAPS];
	bool active[MAX_TAPS] = {};
};

// The loudest echoes off p_surfaces (and off the surfaces already in the slots, which the probe may have missed this
// time), put into r_slots.
template <class Scene>
void update_slots(Scene &p_scene, const LocalVector<Surface> &p_surfaces, const Vector3 &p_listener, const Vector3 &p_source, Slots &r_slots) {
	LocalVector<Reflection> found;
	auto try_surface = [&](const Surface &p_surface) {
		for (const Reflection &reflection : found) {
			if (reflection.surface.is_same_plane(p_surface)) {
				return;
			}
		}
		Reflection reflection;
		if (reflect(p_scene, p_surface, p_listener, p_source, reflection)) {
			found.push_back(reflection);
		}
	};
	for (int i = 0; i < MAX_TAPS; i++) {
		if (r_slots.active[i]) {
			try_surface(r_slots.reflections[i].surface);
		}
	}
	for (const Surface &surface : p_surfaces) {
		try_surface(surface);
	}
	// Loudest first; only the loudest MAX_TAPS are heard.
	const int keep = MIN((int)found.size(), MAX_TAPS);
	for (int i = 0; i < keep; i++) {
		for (int j = i + 1; j < (int)found.size(); j++) {
			if (found[j].gain > found[i].gain) {
				SWAP(found[i], found[j]);
			}
		}
	}
	bool was_active[MAX_TAPS];
	bool placed[MAX_TAPS] = {};
	for (int slot = 0; slot < MAX_TAPS; slot++) {
		was_active[slot] = r_slots.active[slot];
		r_slots.active[slot] = false;
		for (int i = 0; was_active[slot] && i < keep; i++) {
			if (!placed[i] && found[i].surface.is_same_plane(r_slots.reflections[slot].surface)) {
				r_slots.reflections[slot] = found[i];
				r_slots.active[slot] = true;
				placed[i] = true;
				break;
			}
		}
	}
	for (int slot = 0; slot < MAX_TAPS; slot++) {
		for (int i = 0; !was_active[slot] && !r_slots.active[slot] && i < keep; i++) {
			if (!placed[i]) {
				r_slots.reflections[slot] = found[i];
				r_slots.active[slot] = true;
				placed[i] = true;
			}
		}
	}
}

// What the mixer is told for one sound: each tap's delay and its volume on the channel pairs of its bus.
struct Taps {
	float delay[MAX_TAPS] = {}; // Seconds.
	AudioFrame volume[MAX_TAPS][CHANNEL_PAIRS] = {};

	bool is_silent() const;
	bool operator==(const Taps &p_other) const;
};

} // namespace AudioReflections

// One playing sound's delay line and its taps. process() is the mixer thread's; init() allocates and is not.
class AudioReflectionDelayLine {
	LocalVector<float> ring;
	int write_position = 0;
	int rate = 48000;
	double delay_frames[AudioReflections::MAX_TAPS] = {};
	AudioFrame volume[AudioReflections::MAX_TAPS][AudioReflections::CHANNEL_PAIRS] = {};
	bool sounding[AudioReflections::MAX_TAPS] = {};

public:
	void init(int p_mix_rate);
	// Takes the mono mix of p_input into the line and adds each tap of it, at the volumes settling towards p_target's, to
	// the p_channel_count buffers of p_output.
	void process(const AudioFrame *p_input, int p_frames, const AudioReflections::Taps &p_target, int p_channel_count, AudioFrame *const *p_output);
	bool is_sounding() const;
};
