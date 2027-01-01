/**************************************************************************/
/*  test_audio_diffraction.cpp                                            */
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

TEST_FORCE_LINK(test_audio_diffraction)

#include "core/templates/local_vector.h"
#include "servers/audio/audio_diffraction.h"

namespace TestAudioDiffraction {

// Axis aligned boxes, as colliders are: a segment hits a box where it enters it, and not from inside.
struct BoxScene {
	LocalVector<AABB> boxes;

	void add(const Vector3 &p_min, const Vector3 &p_max) {
		boxes.push_back(AABB(p_min, p_max - p_min));
	}
	// The floor under everything, and a room's ceiling and walls.
	void add_room(const Vector3 &p_min, const Vector3 &p_max) {
		const float t = 0.3f;
		add(Vector3(p_min.x - t, p_min.y - t, p_min.z - t), Vector3(p_max.x + t, p_min.y, p_max.z + t));
		add(Vector3(p_min.x - t, p_max.y, p_min.z - t), Vector3(p_max.x + t, p_max.y + t, p_max.z + t));
		add(Vector3(p_min.x - t, p_min.y, p_min.z - t), Vector3(p_min.x, p_max.y, p_max.z + t));
		add(Vector3(p_max.x, p_min.y, p_min.z - t), Vector3(p_max.x + t, p_max.y, p_max.z + t));
		add(Vector3(p_min.x, p_min.y, p_min.z - t), Vector3(p_max.x, p_max.y, p_min.z));
		add(Vector3(p_min.x, p_min.y, p_max.z), Vector3(p_max.x, p_max.y, p_max.z + t));
	}

	bool cast(const Vector3 &p_from, const Vector3 &p_to, Vector3 &r_position, Vector3 &r_normal) {
		const Vector3 delta = p_to - p_from;
		float best = 2.0f;
		for (const AABB &box : boxes) {
			float enter = 0.0f;
			float leave = 1.0f;
			int axis = -1;
			bool missed = false;
			for (int a = 0; a < 3 && !missed; a++) {
				if (Math::abs(delta[a]) < 1e-9f) {
					missed = p_from[a] < box.position[a] || p_from[a] > box.position[a] + box.size[a];
					continue;
				}
				float near_t = (box.position[a] - p_from[a]) / delta[a];
				float far_t = (box.position[a] + box.size[a] - p_from[a]) / delta[a];
				if (near_t > far_t) {
					SWAP(near_t, far_t);
				}
				if (near_t > enter) {
					enter = near_t;
					axis = a;
				}
				leave = MIN(leave, far_t);
				missed = enter > leave;
			}
			if (!missed && axis >= 0 && enter < best) {
				best = enter;
				r_normal = Vector3();
				r_normal[axis] = delta[axis] > 0 ? -1.0f : 1.0f;
			}
		}
		if (best > 1.0f) {
			return false;
		}
		r_position = p_from + delta * best;
		return true;
	}

	bool visible(const Vector3 &p_from, const Vector3 &p_to) {
		Vector3 position, normal;
		return !cast(p_from, p_to, position, normal);
	}
};

// What a wall of the default material lets through.
static constexpr float WALL_GAIN = 0.3f;
static constexpr float WALL_CUTOFF = 1500.0f;

// The level, in dB, of pink noise through a gain and the occlusion low-pass.
static float level_db(float p_gain, float p_cutoff, float p_low_gain = 1.0f) {
	float energy = 0.0f;
	for (int band = 0; band < AudioDiffraction::BANDS; band++) {
		const float ratio = AudioDiffraction::BAND_HZ[band] / p_cutoff;
		const float shelf = p_low_gain == 1.0f ? 1.0f : AudioOcclusion::get_low_shelf_power(AudioDiffraction::BAND_HZ[band], p_low_gain);
		energy += shelf * p_gain * p_gain / (1.0f + ratio * ratio * ratio * ratio);
	}
	return 10.0f * Math::log(energy / AudioDiffraction::BANDS) / (float)Math::log(10.0);
}

TEST_CASE("[AudioDiffraction] The barrier loss matches the published values") {
	// Kurze and Anderson's fit: 5 dB at grazing, about 13 dB at N = 1 and 23 dB at N = 10.
	CHECK(AudioDiffraction::get_barrier_attenuation_db(0.0f) == doctest::Approx(5.0f));
	CHECK(AudioDiffraction::get_barrier_attenuation_db(1.0f) == doctest::Approx(13.09f).epsilon(0.002));
	CHECK(AudioDiffraction::get_barrier_attenuation_db(10.0f) == doctest::Approx(22.98f).epsilon(0.002));
	// Maekawa's measurements, as the curve 10 log10(3 + 20 N) drawn through them, within a decibel from N = 1 up.
	for (float n = 1.0f; n <= 12.0f; n += 0.5f) {
		const float maekawa = 10.0f * Math::log(3.0f + 20.0f * n) / (float)Math::log(10.0);
		CHECK(Math::abs(AudioDiffraction::get_barrier_attenuation_db(n) - maekawa) < 1.0f);
	}

	// One edge, 0.343 m longer than straight: N = 2 at 1 kHz.
	AudioDiffraction::Path path;
	path.length = 10.343f;
	CHECK(AudioDiffraction::get_path_attenuation_db(path, 10.0f, 1000.0f) == doctest::Approx(AudioDiffraction::get_barrier_attenuation_db(2.0f)).epsilon(0.001));
	CHECK(AudioDiffraction::get_path_attenuation_db(path, 10.0f, 125.0f) < AudioDiffraction::get_path_attenuation_db(path, 10.0f, 4000.0f));
	// ISO 9613-2: C3 goes from 1 (edges together) to 3 (far apart), and the loss stops at 20 or 25 dB.
	AudioDiffraction::Path two = path;
	two.edge_spacing = 1e-4f;
	CHECK(AudioDiffraction::get_path_attenuation_db(two, 10.0f, 1000.0f) == doctest::Approx(AudioDiffraction::get_barrier_attenuation_db(2.0f)).epsilon(0.001));
	two.edge_spacing = 100.0f;
	CHECK(AudioDiffraction::get_path_attenuation_db(two, 10.0f, 1000.0f) == doctest::Approx(AudioDiffraction::get_barrier_attenuation_db(6.0f)).epsilon(0.001));
	path.length = 40.0f;
	two.length = 40.0f;
	CHECK(AudioDiffraction::get_path_attenuation_db(path, 10.0f, 8000.0f) == 20.0f);
	CHECK(AudioDiffraction::get_path_attenuation_db(two, 10.0f, 8000.0f) == 25.0f);
}

TEST_CASE("[AudioDiffraction] Nothing to add leaves what comes through the wall exactly as it was") {
	AudioDiffraction::Paths none;
	float gain = 0.0f;
	float cutoff = 0.0f;
	float gain_low = 1.0f;
	AudioDiffraction::combine(none, 1.0f, 0.2734f, 1234.5f, gain, cutoff, gain_low);
	CHECK(gain == 0.2734f);
	CHECK(cutoff == 1234.5f);
	CHECK(AudioDiffraction::get_bend(none, 1.0f, 0.3f, 1500.0f, Vector3(1, 0, 0)) == Vector3());

	// A way round that all but nothing arrives by changes all but nothing.
	AudioDiffraction::Paths faint;
	faint.count = 1;
	faint.direct_length = 1.0f;
	faint.paths[0].length = 1000.0f;
	gain_low = 1.0f;
	AudioDiffraction::combine(faint, 1.0f, WALL_GAIN, WALL_CUTOFF, gain, cutoff, gain_low);
	CHECK(gain == doctest::Approx(WALL_GAIN).epsilon(0.001));
	CHECK(cutoff == WALL_CUTOFF);
}

// A range of shelves 6 m long, 2.2 m high and 0.6 m deep between a listener and a sound 2 m apart.
TEST_CASE("[AudioDiffraction] Over one range of shelves") {
	BoxScene scene;
	scene.add_room(Vector3(-6, 0, -8), Vector3(6, 4, 4));
	scene.add(Vector3(-3, 0, -1.3f), Vector3(3, 2.2f, -0.7f));
	const Vector3 listener(0, 1.6f, 0);
	const Vector3 source(0, 1.2f, -2);
	REQUIRE_FALSE(scene.visible(listener, source));

	AudioDiffraction::Paths paths;
	AudioDiffraction::find_paths(scene, listener, source, 8.0f, paths);
	REQUIRE(paths.count >= 1);
	// The shortest is over the top: up to the near edge, across the depth and down.
	const float exact = listener.distance_to(Vector3(0, 2.2f, -0.7f)) + 0.6f + Vector3(0, 2.2f, -1.3f).distance_to(source);
	float shortest = 1e9f;
	for (int i = 0; i < paths.count; i++) {
		shortest = MIN(shortest, paths.paths[i].length);
	}
	MESSAGE("over the shelves: ", shortest, " m found, ", exact, " m exact, ", paths.rays, " rays");
	CHECK(shortest == doctest::Approx(exact).epsilon(0.05));

	float gain, cutoff;
	float gain_low = 1.0f;
	AudioDiffraction::combine(paths, 1.0f, WALL_GAIN, WALL_CUTOFF, gain, cutoff, gain_low);
	const float before = level_db(WALL_GAIN, WALL_CUTOFF);
	const float after = level_db(gain, cutoff, gain_low);
	// What the formula gives for the exact path, with the wall's share: pink noise, band by band.
	AudioDiffraction::Paths over;
	over.count = paths.count;
	over.direct_length = paths.direct_length;
	for (int i = 0; i < paths.count; i++) {
		over.paths[i] = paths.paths[i];
	}
	float diffracted[AudioDiffraction::BANDS];
	AudioDiffraction::get_band_energies(over, diffracted);
	float wanted = 0.0f;
	for (int band = 0; band < AudioDiffraction::BANDS; band++) {
		const float ratio = AudioDiffraction::BAND_HZ[band] / WALL_CUTOFF;
		wanted += MIN(1.0f, WALL_GAIN * WALL_GAIN / (1.0f + ratio * ratio * ratio * ratio) + diffracted[band]);
	}
	const float wanted_db = 10.0f * Math::log(wanted / AudioDiffraction::BANDS) / (float)Math::log(10.0);
	MESSAGE("level: ", before, " dB through the wall, ", after, " dB with the way over, ", wanted_db, " dB by the bands; gain ", gain, ", cutoff ", cutoff);
	// Behind 2.2 m of shelves a wall of the default material still carries most of it; see the next test for a wall
	// that carries little.
	CHECK(after > before + 0.7f);
	float quiet_gain, quiet_cutoff;
	float quiet_gain_low = 1.0f;
	AudioDiffraction::combine(paths, 1.0f, 0.05f, 600.0f, quiet_gain, quiet_cutoff, quiet_gain_low);
	MESSAGE("behind a solid screen: ", level_db(0.05f, 600.0f), " dB through, ", level_db(quiet_gain, quiet_cutoff, quiet_gain_low), " dB with the way over");
	CHECK(level_db(quiet_gain, quiet_cutoff, quiet_gain_low) > level_db(0.05f, 600.0f) + 10.0f);
	CHECK(after == doctest::Approx(wanted_db).epsilon(0.1));
	CHECK(after < 0.0f);
}

TEST_CASE("[AudioDiffraction] Over three ranges of shelves, by two edges") {
	BoxScene scene;
	scene.add_room(Vector3(-6, 0, -10), Vector3(6, 4, 4));
	for (int i = 0; i < 3; i++) {
		scene.add(Vector3(-4, 0, -1.3f - i * 2.0f), Vector3(4, 2.2f, -0.7f - i * 2.0f));
	}
	const Vector3 listener(0, 1.6f, 0);
	const Vector3 source(0, 1.2f, -6);
	AudioDiffraction::Paths paths;
	AudioDiffraction::find_paths(scene, listener, source, 8.0f, paths);
	const float exact = listener.distance_to(Vector3(0, 2.2f, -0.7f)) + 4.6f + Vector3(0, 2.2f, -5.3f).distance_to(source);
	bool found = false;
	for (int i = 0; i < paths.count; i++) {
		if (paths.paths[i].edge_spacing > 4.0f && Math::abs(paths.paths[i].length - exact) < 0.15f) {
			found = true;
			CHECK(paths.paths[i].toward.y > 0.0f);
		}
	}
	float gain, cutoff;
	float gain_low = 1.0f;
	AudioDiffraction::combine(paths, 1.0f, WALL_GAIN * WALL_GAIN * WALL_GAIN, WALL_CUTOFF / Math::sqrt(3.0f), gain, cutoff, gain_low);
	MESSAGE("three ranges: ", level_db(WALL_GAIN * WALL_GAIN * WALL_GAIN, WALL_CUTOFF / Math::sqrt(3.0f)), " dB through them, ", level_db(gain, cutoff, gain_low), " dB with the way over");
	CHECK(found);
	CHECK(level_db(gain, cutoff, gain_low) > level_db(WALL_GAIN * WALL_GAIN * WALL_GAIN, WALL_CUTOFF / Math::sqrt(3.0f)) + 10.0f);
}

// A porch and a hall with a 1.2 m doorway in the wall between, 2 m to the listener's right.
TEST_CASE("[AudioDiffraction] Through a doorway, from the side the door is on") {
	BoxScene scene;
	scene.add(Vector3(-8, -0.3f, -8), Vector3(8, 0, 4));
	scene.add(Vector3(-8, 0, -1.3f), Vector3(1.4f, 3, -1.0f));
	scene.add(Vector3(2.6f, 0, -1.3f), Vector3(8, 3, -1.0f));
	scene.add(Vector3(1.4f, 2.1f, -1.3f), Vector3(2.6f, 3, -1.0f));
	scene.add(Vector3(-8, 3, -8), Vector3(8, 3.3f, 4));
	// Its ends run into side walls: no way round them.
	scene.add(Vector3(-8.3f, 0, -8), Vector3(-7.9f, 3, 4));
	scene.add(Vector3(7.9f, 0, -8), Vector3(8.3f, 3, 4));
	const Vector3 listener(0, 1.6f, 0);
	const Vector3 source(-1.0f, 1.2f, -4);
	REQUIRE_FALSE(scene.visible(listener, source));

	AudioDiffraction::Paths paths;
	AudioDiffraction::find_paths(scene, listener, source, 8.0f, paths);
	REQUIRE(paths.count == 1);
	MESSAGE("doorway: ", paths.paths[0].length, " m round, ", paths.direct_length, " m straight, toward ", paths.paths[0].toward, ", ", paths.rays, " rays");
	CHECK(paths.paths[0].toward.x > 0.6f);
	// The near jamb is the edge: the way bends there.
	const float exact = listener.distance_to(Vector3(1.4f, 1.5f, -1.0f)) + Vector3(1.4f, 1.5f, -1.3f).distance_to(source) + 0.3f;
	CHECK(paths.paths[0].length == doctest::Approx(exact).epsilon(0.08));

	const Vector3 bend = AudioDiffraction::get_bend(paths, 1.0f, 0.03f, 500.0f, source - listener);
	const Vector3 heard = ((source - listener).normalized() + bend).normalized();
	CHECK(heard.x > 0.5f);
	float gain, cutoff;
	float gain_low = 1.0f;
	AudioDiffraction::combine(paths, 1.0f, 0.03f, 500.0f, gain, cutoff, gain_low);
	CHECK(level_db(gain, cutoff, gain_low) > level_db(0.03f, 500.0f) + 12.0f);
}

// The library game's porch: the double door's leaf stands open beside the listener, the doorway leads into a lobby, and
// the radio is behind a counter screen that is open above 2.3 m. The way there goes round the leaf and then over the screen.
TEST_CASE("[AudioDiffraction] Through a doorway and then over a screen") {
	BoxScene scene;
	scene.add(Vector3(-2, -0.3f, -10), Vector3(11, 0, 4));
	scene.add(Vector3(-2, 0, 0.1f), Vector3(3.66f, 3, 0.3f));
	scene.add(Vector3(5.36f, 0, 0.1f), Vector3(11, 3, 0.3f));
	scene.add(Vector3(3.66f, 2.6f, 0.1f), Vector3(5.36f, 3, 0.3f));
	scene.add(Vector3(3.58f, 0, 0.3f), Vector3(3.64f, 2.6f, 1.16f));
	scene.add(Vector3(-2, 0, -4.4f), Vector3(11, 2.3f, -4.34f));
	scene.add(Vector3(-2, 5, -10), Vector3(11, 5.3f, 0.1f));
	scene.add(Vector3(-2.3f, 0, -10), Vector3(-2, 5, 4));
	scene.add(Vector3(11, 0, -10), Vector3(11.3f, 5, 4));
	scene.add(Vector3(-2, 0, -10.3f), Vector3(11, 5, -10));
	const Vector3 listener(3.0f, 1.6f, 1.8f);
	const Vector3 source(5.85f, 1.1f, -4.63f);
	REQUIRE_FALSE(scene.visible(listener, source));

	AudioDiffraction::Paths paths;
	AudioDiffraction::find_paths(scene, listener, source, 8.0f, paths);
	REQUIRE(paths.count >= 1);
	MESSAGE("porch: ", paths.paths[0].length, " m round, ", paths.direct_length, " m straight, toward ", paths.paths[0].toward, ", ", paths.rays, " rays");
	CHECK(paths.paths[0].length < paths.direct_length + 2.5f);
	CHECK(paths.paths[0].toward.x > 0.1f);
	float gain, cutoff;
	float gain_low = 1.0f;
	AudioDiffraction::combine(paths, 1.0f, 0.04f, 600.0f, gain, cutoff, gain_low);
	CHECK(level_db(gain, cutoff, gain_low) > level_db(0.04f, 600.0f) + 8.0f);
}

TEST_CASE("[AudioDiffraction] Nothing finds its way out of a sealed room, or into one") {
	BoxScene scene;
	scene.add(Vector3(-20, -0.3f, -20), Vector3(20, 0, 20));
	// A box of walls whose corners overlap, as built rooms do.
	scene.add_room(Vector3(-2, 0, -7), Vector3(2, 3, -3));
	const Vector3 outside(0, 1.6f, 0);
	const Vector3 inside(0.5f, 1.2f, -5);
	for (int i = 0; i < 40; i++) {
		// Round the room, near and far.
		const float angle = Math::TAU * i / 40.0f;
		const float radius = i % 2 ? 3.2f : 6.0f;
		const Vector3 listener = Vector3(Math::cos(angle) * radius, 0.3f + (i % 5), -5 + Math::sin(angle) * radius);
		if (AABB(Vector3(-2.3f, -0.3f, -7.3f), Vector3(4.6f, 3.6f, 4.6f)).has_point(listener)) {
			continue;
		}
		AudioDiffraction::Paths paths;
		AudioDiffraction::find_paths(scene, listener, inside, 12.0f, paths);
		CHECK_MESSAGE(paths.count == 0, "a way in from ", listener);
		AudioDiffraction::find_paths(scene, inside, listener, 12.0f, paths);
		CHECK_MESSAGE(paths.count == 0, "a way out to ", listener);
	}
	AudioDiffraction::Paths paths;
	AudioDiffraction::find_paths(scene, outside, inside, 12.0f, paths);
	CHECK(paths.count == 0);
}

TEST_CASE("[AudioDiffraction] The level moves smoothly as the listener walks behind a range of shelves") {
	BoxScene scene;
	scene.add(Vector3(-20, -0.3f, -20), Vector3(20, 0, 20));
	scene.add(Vector3(0, 0, -1.3f), Vector3(6, 2.2f, -0.7f));
	const Vector3 source(2, 1.2f, -2.5f);
	AudioOcclusion::Smoother smoother;
	AudioOcclusion::Smoother without;
	float last = 0.0f;
	float worst_step = 0.0f;
	float worst_step_without = 0.0f;
	float last_without = 0.0f;
	// A walk from in sight to well behind it at 1.4 m/s, ten updates a second.
	for (int step = 0; step <= 50; step++) {
		const Vector3 listener(-3.0f + step * 0.14f, 1.6f, 0.5f);
		const bool blocked = !scene.visible(listener, source);
		float gain = blocked ? 0.05f : 1.0f;
		float cutoff = blocked ? 600.0f : AudioOcclusion::OPEN_CUTOFF_HZ;
		without.update(gain, cutoff, 0.1f);
		float gain_low = 1.0f;
		if (blocked) {
			AudioDiffraction::Paths paths;
			AudioDiffraction::find_paths(scene, listener, source, 8.0f, paths);
			AudioDiffraction::combine(paths, 1.0f, gain, cutoff, gain, cutoff, gain_low);
		}
		smoother.update(gain, cutoff, 0.1f, gain_low);
		const float level = level_db(smoother.get_gain(), smoother.get_cutoff(), smoother.get_low_gain());
		const float level_without = level_db(without.get_gain(), without.get_cutoff());
		if (step > 0) {
			worst_step = MAX(worst_step, Math::abs(level - last));
			worst_step_without = MAX(worst_step_without, Math::abs(level_without - last_without));
		}
		last = level;
		last_without = level_without;
	}
	MESSAGE("largest step in a tenth of a second: ", worst_step, " dB, without the ways round ", worst_step_without, " dB; ends at ", last, " against ", last_without);
	CHECK(worst_step < 4.0f);
	CHECK(worst_step < worst_step_without * 0.5f);
	CHECK(last > last_without + 6.0f);
}

} // namespace TestAudioDiffraction
