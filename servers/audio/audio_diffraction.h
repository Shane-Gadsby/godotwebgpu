/**************************************************************************/
/*  audio_diffraction.h                                                   */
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
#include "servers/audio/audio_occlusion.h"

// Diffraction: how much of a sound gets to a listener round whatever stands between them, over one or two edges.
//
// The search looks for points round the blocker that see both ends (find_paths()). Each way found is longer than the
// straight line by some delta, and the barrier formula turns delta into a loss per frequency band:
//   - A = 5 + 20 log10( sqrt(2 pi N) / tanh(sqrt(2 pi N)) ) dB, with the Fresnel number N = 2 delta / wavelength:
//     U. J. Kurze and G. S. Anderson, "Sound attenuation by barriers", Applied Acoustics 4 (1971) 35-53, a fit to the
//     measurements of Z. Maekawa, "Noise reduction by screens", Applied Acoustics 1 (1968) 157-173.
//   - Over two edges e apart, N is multiplied by C3 = (1 + (5 wavelength / e)^2) / (1/3 + (5 wavelength / e)^2), and
//     the loss is limited to 20 dB over one edge and 25 dB over two: ISO 9613-2:1996, 7.4.
namespace AudioDiffraction {

constexpr float SPEED_OF_SOUND = 343.0f;
// The octave bands the loss is worked out in.
constexpr int BANDS = 7;
constexpr float BAND_HZ[BANDS] = { 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f };
constexpr float SINGLE_EDGE_LIMIT_DB = 20.0f;
constexpr float DOUBLE_EDGE_LIMIT_DB = 25.0f;
// The ways round that are looked for: one to each side, above and below.
constexpr int DIRECTIONS = 4;
// How far off the blocker's face a point round it is put, in metres.
constexpr float FACE_OFFSET = 0.05f;

struct Path {
	float length = 0.0f; // Listener to source along the way round, in metres.
	float edge_spacing = 0.0f; // Between the two edges; 0 for a way over one.
	Vector3 toward; // From the listener to the first edge, a unit vector.
};

struct Paths {
	Path paths[DIRECTIONS];
	int count = 0;
	float direct_length = 0.0f;
	int rays = 0; // What the search cast.
};

// The Kurze and Anderson loss for a Fresnel number (N <= 0: 5 dB, the value at grazing), without the ISO limits.
float get_barrier_attenuation_db(float p_fresnel_number);
// The loss of one way round in one band, with the second edge's factor and the limit.
float get_path_attenuation_db(const Path &p_path, float p_direct_length, float p_hz);

// What the ways round add, as energy (amplitude squared) in each band, the longer way's spreading loss included, and
// never more than the unobstructed sound.
void get_band_energies(const Paths &p_paths, float r_energy[BANDS]);

// The gain, low-pass cutoff and low shelf (the three numbers occlusion applies) nearest to what comes through the wall
// (p_gain, p_cutoff_hz, r_low_gain) with p_share of the ways round added. Nothing added gives back the wall's own.
void combine(const Paths &p_paths, float p_share, float p_gain, float p_cutoff_hz, float &r_gain, float &r_cutoff_hz, float &r_low_gain);

// The way the sound seems to come from less the way it is (a world vector, listener to sound): the unit vectors to the
// edges and to the source, weighted by what arrives along each.
Vector3 get_bend(const Paths &p_paths, float p_share, float p_gain, float p_cutoff_hz, const Vector3 &p_to_source, float p_low_gain = 1.0f);

// The offsets from the straight line that are tried, out to p_max_distance.
_FORCE_INLINE_ float get_next_offset(float p_offset, float p_max_distance) {
	return MIN(p_offset + CLAMP(p_offset * 0.25f, 0.25f, 0.75f), p_max_distance);
}

// The search, on any scene with
//   bool cast(const Vector3 &p_from, const Vector3 &p_to, Vector3 &r_position, Vector3 &r_normal);
// which says what a segment hits first. A way round is only kept when every one of its segments is clear.
template <class Scene>
struct Search {
	Scene &scene;
	Vector3 listener;
	Vector3 source;
	Vector3 near_point;
	Vector3 far_point;
	int rays = 0;

	// Points the sweeps saw from one end only, a few for each way off the blocker (each twice as far out as the last),
	// for the ways that bend towards one side at the near end and another at the far end: a doorway to the side, then
	// over a screen.
	struct Seen {
		Vector3 origin;
		Vector3 direction;
		float offset = 0.0f;
		Vector3 point() const { return origin + direction * offset; }
	};
	static constexpr int SEEN_PER_DIRECTION = 5;
	static constexpr int MAX_PAIR_TESTS = 64;
	Seen near_seen[DIRECTIONS * SEEN_PER_DIRECTION];
	Seen far_seen[DIRECTIONS * SEEN_PER_DIRECTION];
	int near_count = 0;
	int far_count = 0;
	int near_in_direction = 0;
	int far_in_direction = 0;
	float near_last = 0.0f;
	float far_last = 0.0f;

	void remember(Seen *p_seen, int &r_count, int &r_in_direction, float &r_last, const Vector3 &p_origin, const Vector3 &p_direction, float p_offset) {
		if (r_in_direction < SEEN_PER_DIRECTION && p_offset >= r_last * 2.0f) {
			p_seen[r_count++] = { p_origin, p_direction, p_offset };
			r_in_direction++;
			r_last = p_offset;
		}
	}

	Search(Scene &p_scene, const Vector3 &p_listener, const Vector3 &p_source) :
			scene(p_scene), listener(p_listener), source(p_source) {}

	bool hit(const Vector3 &p_from, const Vector3 &p_to) {
		Vector3 position, normal;
		rays++;
		return scene.cast(p_from, p_to, position, normal);
	}

	// The shapes a way round can have: over an edge at the near face, one at the far face, or both.
	enum Shape {
		NONE,
		NEAR_EDGE,
		FAR_EDGE,
		BOTH_EDGES,
	};

	bool clear(Shape p_shape, const Vector3 &p_direction, float p_near, float p_far) {
		const Vector3 a = near_point + p_direction * p_near;
		const Vector3 b = far_point + p_direction * p_far;
		switch (p_shape) {
			case NEAR_EDGE:
				return !hit(listener, a) && !hit(a, source);
			case FAR_EDGE:
				return !hit(listener, b) && !hit(b, source);
			case BOTH_EDGES:
				return !hit(listener, a) && !hit(a, b) && !hit(b, source);
			default:
				return false;
		}
	}

	Shape try_offset(const Vector3 &p_direction, float p_offset) {
		const Vector3 a = near_point + p_direction * p_offset;
		const Vector3 b = far_point + p_direction * p_offset;
		const bool sees_a = !hit(listener, a);
		if (sees_a && !hit(a, source)) {
			return NEAR_EDGE;
		}
		if (sees_a) {
			remember(near_seen, near_count, near_in_direction, near_last, near_point, p_direction, p_offset);
		}
		if (!hit(b, source)) {
			if (!hit(listener, b)) {
				return FAR_EDGE;
			}
			remember(far_seen, far_count, far_in_direction, far_last, far_point, p_direction, p_offset);
			if (sees_a && !hit(a, b)) {
				return BOTH_EDGES;
			}
		}
		return NONE;
	}

	// The smallest offset between p_blocked and p_clear that is still clear, with the other edge's held.
	float tighten(Shape p_shape, const Vector3 &p_direction, bool p_far, float p_blocked, float p_clear, float p_other, int p_steps) {
		for (int i = 0; i < p_steps; i++) {
			const float middle = (p_blocked + p_clear) * 0.5f;
			if (clear(p_shape, p_direction, p_far ? p_other : middle, p_far ? middle : p_other)) {
				p_clear = middle;
			} else {
				p_blocked = middle;
			}
		}
		return p_clear;
	}

	// The shortest way over one of the near points and one of the far ones.
	void find_across(Paths &r_paths) {
		bool tried[DIRECTIONS * SEEN_PER_DIRECTION][DIRECTIONS * SEEN_PER_DIRECTION] = {};
		for (int test = 0; test < MAX_PAIR_TESTS; test++) {
			float best = Math::INF;
			int best_near = -1;
			int best_far = -1;
			for (int i = 0; i < near_count; i++) {
				for (int j = 0; j < far_count; j++) {
					const Vector3 a = near_seen[i].point();
					const Vector3 b = far_seen[j].point();
					const float length = listener.distance_to(a) + a.distance_to(b) + b.distance_to(source);
					if (!tried[i][j] && length < best) {
						best = length;
						best_near = i;
						best_far = j;
					}
				}
			}
			if (best_near < 0) {
				return;
			}
			tried[best_near][best_far] = true;
			Seen a = near_seen[best_near];
			Seen b = far_seen[best_far];
			if (hit(a.point(), b.point())) {
				continue;
			}
			// Draw each point in towards the straight line while the way stays clear.
			for (int end = 0; end < 2; end++) {
				Seen &moving = end == 0 ? b : a;
				float blocked = 0.0f;
				float clear_at = moving.offset;
				for (int i = 0; i < 3; i++) {
					moving.offset = (blocked + clear_at) * 0.5f;
					const Vector3 outer = end == 0 ? source : listener;
					if (!hit(outer, moving.point()) && !hit(a.point(), b.point())) {
						clear_at = moving.offset;
					} else {
						blocked = moving.offset;
					}
				}
				moving.offset = clear_at;
			}
			Path path;
			path.edge_spacing = a.point().distance_to(b.point());
			path.length = listener.distance_to(a.point()) + path.edge_spacing + b.point().distance_to(source);
			path.toward = (a.point() - listener).normalized();
			r_paths.paths[r_paths.count++] = path;
			return;
		}
	}

	float get_reach(const Vector3 &p_from, const Vector3 &p_direction, float p_max_distance) {
		Vector3 position, normal;
		rays++;
		return scene.cast(p_from, p_from + p_direction * p_max_distance, position, normal) ? (float)p_from.distance_to(position) - 0.02f : p_max_distance;
	}

	void find(float p_max_distance, Paths &r_paths) {
		r_paths = Paths();
		r_paths.direct_length = listener.distance_to(source);
		if (r_paths.direct_length < 0.05f || p_max_distance <= 0.0f) {
			return;
		}
		const Vector3 axis = (source - listener) / r_paths.direct_length;
		Vector3 near_hit, near_normal, far_hit, far_normal;
		rays += 2;
		if (!scene.cast(listener, source, near_hit, near_normal) || !scene.cast(source, listener, far_hit, far_normal)) {
			r_paths.rays = rays;
			return;
		}
		// Each normal faces the end it was seen from.
		if (near_normal.dot(axis) > 0.0f) {
			near_normal = -near_normal;
		}
		if (far_normal.dot(axis) < 0.0f) {
			far_normal = -far_normal;
		}
		near_point = near_hit + near_normal * FACE_OFFSET;
		far_point = far_hit + far_normal * FACE_OFFSET;

		// Sideways and up along the blocker's face (a floor or ceiling: along x and z).
		const Vector3 up = Math::abs(near_normal.y) > 0.9f ? Vector3(1, 0, 0) : Vector3(0, 1, 0);
		const Vector3 side = near_normal.cross(up).normalized();
		const Vector3 rise = side.cross(near_normal).normalized();
		const Vector3 directions[DIRECTIONS] = { side, -side, rise, -rise };

		for (const Vector3 &direction : directions) {
			// A face ends where something else stands on it (the ceiling, the next wall): no further than that, from
			// whichever of the two faces reaches further. (Only a bound: every way is checked segment by segment.)
			const float reach = MAX(get_reach(near_point, direction, p_max_distance), get_reach(far_point, direction, p_max_distance));
			near_in_direction = far_in_direction = 0;
			near_last = far_last = 0.0f;
			float blocked = 0.0f;
			float offset = MIN(0.25f, reach);
			while (offset > blocked) {
				const Shape shape = try_offset(direction, offset);
				if (shape == NONE) {
					blocked = offset;
					offset = get_next_offset(offset, reach);
					continue;
				}
				float near_offset = offset;
				float far_offset = offset;
				if (shape == NEAR_EDGE) {
					near_offset = tighten(shape, direction, false, blocked, offset, 0.0f, 4);
				} else if (shape == FAR_EDGE) {
					far_offset = tighten(shape, direction, true, blocked, offset, 0.0f, 4);
				} else {
					// Both together, then each on its own.
					float low = blocked, high = offset;
					for (int i = 0; i < 3; i++) {
						const float middle = (low + high) * 0.5f;
						if (clear(shape, direction, middle, middle)) {
							high = middle;
						} else {
							low = middle;
						}
					}
					far_offset = tighten(shape, direction, true, 0.0f, high, high, 3);
					near_offset = tighten(shape, direction, false, 0.0f, high, far_offset, 3);
				}
				Path path;
				const Vector3 a = near_point + direction * near_offset;
				const Vector3 b = far_point + direction * far_offset;
				const Vector3 first = shape == FAR_EDGE ? b : a;
				if (shape == BOTH_EDGES) {
					path.edge_spacing = a.distance_to(b);
					path.length = listener.distance_to(a) + path.edge_spacing + b.distance_to(source);
				} else {
					path.length = listener.distance_to(first) + first.distance_to(source);
				}
				path.toward = (first - listener).normalized();
				r_paths.paths[r_paths.count++] = path;
				break;
			}
		}
		if (r_paths.count == 0) {
			find_across(r_paths);
		}
		r_paths.rays = rays;
	}
};

template <class Scene>
void find_paths(Scene &p_scene, const Vector3 &p_listener, const Vector3 &p_source, float p_max_distance, Paths &r_paths) {
	Search<Scene> search(p_scene, p_listener, p_source);
	search.find(p_max_distance, r_paths);
}

} // namespace AudioDiffraction
