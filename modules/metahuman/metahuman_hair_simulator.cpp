/**************************************************************************/
/*  metahuman_hair_simulator.cpp                                          */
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

#include "metahuman_hair_simulator.h"

#include "core/config/engine.h"
#include "core/io/image.h"
#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/material.h"

#if !defined(REAL_T_IS_DOUBLE)
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#elif defined(__aarch64__) || defined(_M_ARM64)
#include <arm_neon.h>
#elif defined(__wasm_simd128__)
#include <wasm_simd128.h>
#endif
#endif

// The solver ---------------------------------------------------------------------------------------

namespace {

// Where the closest point of the segment a-b to p is.
_FORCE_INLINE_ Vector3 _closest_on_segment(const Vector3 &p_point, const Vector3 &p_a, const Vector3 &p_b) {
	const Vector3 axis = p_b - p_a;
	const float length_squared = axis.length_squared();
	if (length_squared < 1e-10f) {
		return p_a;
	}
	return p_a + axis * CLAMP((float)(p_point - p_a).dot(axis) / length_squared, 0.0f, 1.0f);
}

// Four numbers worked on at once: one lane per guide. The points of a guide depend on each other
// (each segment moves the point the next one starts at), guides do not, so four of them go through
// the solver side by side. Every operation here is the IEEE one of the scalar code, in the same
// order, so the result is the same.
#if !defined(REAL_T_IS_DOUBLE) && (defined(__SSE2__) || defined(_M_X64))

typedef __m128 Lanes;
typedef __m128 Mask;
_FORCE_INLINE_ Lanes lanes_load(const real_t *p_from) {
	return _mm_loadu_ps(p_from);
}
_FORCE_INLINE_ void lanes_store(real_t *p_to, Lanes p_value) {
	_mm_storeu_ps(p_to, p_value);
}
_FORCE_INLINE_ Lanes lanes_all(real_t p_value) {
	return _mm_set1_ps(p_value);
}
_FORCE_INLINE_ Lanes lanes_add(Lanes a, Lanes b) {
	return _mm_add_ps(a, b);
}
_FORCE_INLINE_ Lanes lanes_sub(Lanes a, Lanes b) {
	return _mm_sub_ps(a, b);
}
_FORCE_INLINE_ Lanes lanes_mul(Lanes a, Lanes b) {
	return _mm_mul_ps(a, b);
}
_FORCE_INLINE_ Lanes lanes_div(Lanes a, Lanes b) {
	return _mm_div_ps(a, b);
}
_FORCE_INLINE_ Lanes lanes_sqrt(Lanes a) {
	return _mm_sqrt_ps(a);
}
_FORCE_INLINE_ Lanes lanes_min(Lanes a, Lanes b) {
	return _mm_min_ps(a, b);
}
_FORCE_INLINE_ Lanes lanes_max(Lanes a, Lanes b) {
	return _mm_max_ps(a, b);
}
_FORCE_INLINE_ Mask lanes_greater(Lanes a, Lanes b) {
	return _mm_cmpgt_ps(a, b);
}
_FORCE_INLINE_ Mask lanes_both(Mask a, Mask b) {
	return _mm_and_ps(a, b);
}
_FORCE_INLINE_ bool lanes_any(Mask a) {
	return _mm_movemask_ps(a) != 0;
}
_FORCE_INLINE_ Lanes lanes_select(Mask p_mask, Lanes a, Lanes b) {
	return _mm_or_ps(_mm_and_ps(p_mask, a), _mm_andnot_ps(p_mask, b));
}

#elif !defined(REAL_T_IS_DOUBLE) && (defined(__aarch64__) || defined(_M_ARM64))

typedef float32x4_t Lanes;
typedef uint32x4_t Mask;
_FORCE_INLINE_ Lanes lanes_load(const real_t *p_from) {
	return vld1q_f32(p_from);
}
_FORCE_INLINE_ void lanes_store(real_t *p_to, Lanes p_value) {
	vst1q_f32(p_to, p_value);
}
_FORCE_INLINE_ Lanes lanes_all(real_t p_value) {
	return vdupq_n_f32(p_value);
}
_FORCE_INLINE_ Lanes lanes_add(Lanes a, Lanes b) {
	return vaddq_f32(a, b);
}
_FORCE_INLINE_ Lanes lanes_sub(Lanes a, Lanes b) {
	return vsubq_f32(a, b);
}
_FORCE_INLINE_ Lanes lanes_mul(Lanes a, Lanes b) {
	return vmulq_f32(a, b);
}
_FORCE_INLINE_ Lanes lanes_div(Lanes a, Lanes b) {
	return vdivq_f32(a, b);
}
_FORCE_INLINE_ Lanes lanes_sqrt(Lanes a) {
	return vsqrtq_f32(a);
}
_FORCE_INLINE_ Lanes lanes_min(Lanes a, Lanes b) {
	return vminq_f32(a, b);
}
_FORCE_INLINE_ Lanes lanes_max(Lanes a, Lanes b) {
	return vmaxq_f32(a, b);
}
_FORCE_INLINE_ Mask lanes_greater(Lanes a, Lanes b) {
	return vcgtq_f32(a, b);
}
_FORCE_INLINE_ Mask lanes_both(Mask a, Mask b) {
	return vandq_u32(a, b);
}
_FORCE_INLINE_ bool lanes_any(Mask a) {
	return vmaxvq_u32(a) != 0;
}
_FORCE_INLINE_ Lanes lanes_select(Mask p_mask, Lanes a, Lanes b) {
	return vbslq_f32(p_mask, a, b);
}

#elif !defined(REAL_T_IS_DOUBLE) && defined(__wasm_simd128__)

typedef v128_t Lanes;
typedef v128_t Mask;
_FORCE_INLINE_ Lanes lanes_load(const real_t *p_from) {
	return wasm_v128_load(p_from);
}
_FORCE_INLINE_ void lanes_store(real_t *p_to, Lanes p_value) {
	wasm_v128_store(p_to, p_value);
}
_FORCE_INLINE_ Lanes lanes_all(real_t p_value) {
	return wasm_f32x4_splat(p_value);
}
_FORCE_INLINE_ Lanes lanes_add(Lanes a, Lanes b) {
	return wasm_f32x4_add(a, b);
}
_FORCE_INLINE_ Lanes lanes_sub(Lanes a, Lanes b) {
	return wasm_f32x4_sub(a, b);
}
_FORCE_INLINE_ Lanes lanes_mul(Lanes a, Lanes b) {
	return wasm_f32x4_mul(a, b);
}
_FORCE_INLINE_ Lanes lanes_div(Lanes a, Lanes b) {
	return wasm_f32x4_div(a, b);
}
_FORCE_INLINE_ Lanes lanes_sqrt(Lanes a) {
	return wasm_f32x4_sqrt(a);
}
_FORCE_INLINE_ Lanes lanes_min(Lanes a, Lanes b) {
	return wasm_f32x4_pmin(a, b);
}
_FORCE_INLINE_ Lanes lanes_max(Lanes a, Lanes b) {
	return wasm_f32x4_pmax(a, b);
}
_FORCE_INLINE_ Mask lanes_greater(Lanes a, Lanes b) {
	return wasm_f32x4_gt(a, b);
}
_FORCE_INLINE_ Mask lanes_both(Mask a, Mask b) {
	return wasm_v128_and(a, b);
}
_FORCE_INLINE_ bool lanes_any(Mask a) {
	return wasm_v128_any_true(a);
}
_FORCE_INLINE_ Lanes lanes_select(Mask p_mask, Lanes a, Lanes b) {
	return wasm_v128_bitselect(a, b, p_mask);
}

#else

struct Lanes {
	real_t v[4];
};
struct Mask {
	bool v[4];
};
#define LANES_OP(m_name, m_type, m_expression) \
	_FORCE_INLINE_ m_type m_name(Lanes a, Lanes b) { \
		m_type r; \
		for (int i = 0; i < 4; i++) { \
			r.v[i] = m_expression; \
		} \
		return r; \
	}
LANES_OP(lanes_add, Lanes, a.v[i] + b.v[i])
LANES_OP(lanes_sub, Lanes, a.v[i] - b.v[i])
LANES_OP(lanes_mul, Lanes, a.v[i] * b.v[i])
LANES_OP(lanes_div, Lanes, a.v[i] / b.v[i])
LANES_OP(lanes_min, Lanes, MIN(a.v[i], b.v[i]))
LANES_OP(lanes_max, Lanes, MAX(a.v[i], b.v[i]))
LANES_OP(lanes_greater, Mask, a.v[i] > b.v[i])
#undef LANES_OP
_FORCE_INLINE_ Lanes lanes_load(const real_t *p_from) {
	return Lanes{ { p_from[0], p_from[1], p_from[2], p_from[3] } };
}
_FORCE_INLINE_ void lanes_store(real_t *p_to, Lanes p_value) {
	for (int i = 0; i < 4; i++) {
		p_to[i] = p_value.v[i];
	}
}
_FORCE_INLINE_ Lanes lanes_all(real_t p_value) {
	return Lanes{ { p_value, p_value, p_value, p_value } };
}
_FORCE_INLINE_ Lanes lanes_sqrt(Lanes a) {
	return Lanes{ { Math::sqrt(a.v[0]), Math::sqrt(a.v[1]), Math::sqrt(a.v[2]), Math::sqrt(a.v[3]) } };
}
_FORCE_INLINE_ Mask lanes_both(Mask a, Mask b) {
	return Mask{ { a.v[0] && b.v[0], a.v[1] && b.v[1], a.v[2] && b.v[2], a.v[3] && b.v[3] } };
}
_FORCE_INLINE_ bool lanes_any(Mask a) {
	return a.v[0] || a.v[1] || a.v[2] || a.v[3];
}
_FORCE_INLINE_ Lanes lanes_select(Mask p_mask, Lanes a, Lanes b) {
	Lanes r;
	for (int i = 0; i < 4; i++) {
		r.v[i] = p_mask.v[i] ? a.v[i] : b.v[i];
	}
	return r;
}

#endif

struct Lanes3 {
	Lanes x, y, z;
};
_FORCE_INLINE_ Lanes3 lanes_load3(const real_t *p_from, int p_point) {
	const real_t *at = p_from + p_point * 12;
	return Lanes3{ lanes_load(at), lanes_load(at + 4), lanes_load(at + 8) };
}
_FORCE_INLINE_ void lanes_store3(real_t *p_to, int p_point, const Lanes3 &p_value) {
	real_t *at = p_to + p_point * 12;
	lanes_store(at, p_value.x);
	lanes_store(at + 4, p_value.y);
	lanes_store(at + 8, p_value.z);
}
_FORCE_INLINE_ Lanes3 lanes_add3(const Lanes3 &a, const Lanes3 &b) {
	return Lanes3{ lanes_add(a.x, b.x), lanes_add(a.y, b.y), lanes_add(a.z, b.z) };
}
_FORCE_INLINE_ Lanes3 lanes_sub3(const Lanes3 &a, const Lanes3 &b) {
	return Lanes3{ lanes_sub(a.x, b.x), lanes_sub(a.y, b.y), lanes_sub(a.z, b.z) };
}
_FORCE_INLINE_ Lanes3 lanes_scale3(const Lanes3 &a, Lanes b) {
	return Lanes3{ lanes_mul(a.x, b), lanes_mul(a.y, b), lanes_mul(a.z, b) };
}
_FORCE_INLINE_ Lanes lanes_dot3(const Lanes3 &a, const Lanes3 &b) {
	return lanes_add(lanes_add(lanes_mul(a.x, b.x), lanes_mul(a.y, b.y)), lanes_mul(a.z, b.z));
}
_FORCE_INLINE_ Lanes3 lanes_all3(const Vector3 &p_value) {
	return Lanes3{ lanes_all(p_value.x), lanes_all(p_value.y), lanes_all(p_value.z) };
}

// The first point of a guide that collides: the root part lies on the scalp, inside the skull's
// sphere; colliding it would fight the shape constraint every iteration and never settle.
int _first_colliding(int p_point_count) {
	int p = 1;
	while (p < p_point_count && float(p) / (p_point_count - 1) < 0.2f) {
		p++;
	}
	return p;
}

// The bounds of a capsule, its ends and radius alike.
struct CapsuleBounds {
	Vector3 low;
	Vector3 high;
};

// Runs j.steps steps for the guides of one block: p_guides, four of them (the same one more than
// once when fewer are left). What a step reads is copied into r_scratch, one lane per guide.
void _solve_block(MetaHumanHairSimulator::Job &j, const int p_guides[4], float p_scale, const real_t *p_stiffness,
		const CapsuleBounds *p_bounds, real_t *r_scratch) {
	const int point_count = j.point_count;
	const int capsules = j.colliders.size();
	real_t *positions = r_scratch;
	real_t *previous = positions + point_count * 12;
	real_t *targets = previous + point_count * 12;
	real_t *lengths = targets + point_count * 12; // 4 per point.
	real_t *limits = lengths + point_count * 4; // 4 per point and capsule.

	for (int lane = 0; lane < 4; lane++) {
		const int base = p_guides[lane] * point_count;
		for (int p = 0; p < point_count; p++) {
			const int at = p * 12 + lane;
			for (int axis = 0; axis < 3; axis++) {
				positions[at + axis * 4] = j.positions[base + p][axis];
				previous[at + axis * 4] = j.previous[base + p][axis];
				targets[at + axis * 4] = j.targets[base + p][axis];
			}
			lengths[p * 4 + lane] = j.segment_lengths[base + p] * p_scale;
			for (int c = 0; c < capsules; c++) {
				// Never push a point farther out than it was groomed: a collider fitted a little
				// large (or one that covers hair lying under a collar) leaves the style alone.
				const float radius = (j.colliders[c].radius + j.margin) * p_scale;
				limits[(c * point_count + p) * 4 + lane] = MIN(radius, j.rest_distances[(base + p) * capsules + c] * p_scale);
			}
		}
	}

	const float step = j.settings.get_step();
	float kept = 1.0f - CLAMP(j.settings.damping, 0.0f, 1.0f);
	if (j.step_ratio != 1.0f) {
		kept = Math::pow(kept, j.step_ratio);
	}
	const Lanes keep = lanes_all(kept);
	Vector3 pull_of[4];
	for (int lane = 0; lane < 4; lane++) {
		pull_of[lane] = j.accelerations[p_guides[lane]] * step * step;
	}
	Lanes3 pull;
	{
		real_t values[12];
		for (int lane = 0; lane < 4; lane++) {
			values[lane] = pull_of[lane].x;
			values[4 + lane] = pull_of[lane].y;
			values[8 + lane] = pull_of[lane].z;
		}
		pull = lanes_load3(values, 0);
	}
	const int first_colliding = _first_colliding(point_count);
	const Lanes half = lanes_all(0.5f);
	const Lanes one = lanes_all(1.0f);
	const Lanes zero = lanes_all(0.0f);
	const Lanes tiny_length = lanes_all(1e-7f);
	const Lanes tiny_distance = lanes_all(1e-12f);
	LocalVector<int> &reachable = j.near_colliders;

	for (int s = 0; s < j.steps; s++) {
		// The roots follow the skin, everything else carries on and falls.
		const Lanes3 root = lanes_load3(targets, 0);
		lanes_store3(positions, 0, root);
		lanes_store3(previous, 0, root);
		for (int p = 1; p < point_count; p++) {
			const Lanes3 position = lanes_load3(positions, p);
			const Lanes3 velocity = lanes_scale3(lanes_sub3(position, lanes_load3(previous, p)), keep);
			lanes_store3(previous, p, position);
			lanes_store3(positions, p, lanes_add3(position, lanes_add3(velocity, pull)));
		}

		// The colliders these guides can reach this step.
		reachable.clear();
		if (capsules > 0 && first_colliding < point_count) {
			Lanes3 low = lanes_load3(positions, first_colliding);
			Lanes3 high = low;
			for (int p = first_colliding; p < point_count; p++) {
				for (const real_t *from : { (const real_t *)positions, (const real_t *)targets }) {
					const Lanes3 at = lanes_load3(from, p);
					low = Lanes3{ lanes_min(low.x, at.x), lanes_min(low.y, at.y), lanes_min(low.z, at.z) };
					high = Lanes3{ lanes_max(high.x, at.x), lanes_max(high.y, at.y), lanes_max(high.z, at.z) };
				}
			}
			real_t lows[12];
			real_t highs[12];
			lanes_store3(lows, 0, low);
			lanes_store3(highs, 0, high);
			// What the constraints can move a point by within the step, on top.
			const float reach = 0.05f * p_scale;
			for (int c = 0; c < capsules; c++) {
				bool overlaps = true;
				for (int axis = 0; axis < 3 && overlaps; axis++) {
					const real_t *l = lows + axis * 4;
					const real_t *h = highs + axis * 4;
					overlaps = MIN(MIN(l[0], l[1]), MIN(l[2], l[3])) - reach <= p_bounds[c].high[axis] &&
							MAX(MAX(h[0], h[1]), MAX(h[2], h[3])) + reach >= p_bounds[c].low[axis];
				}
				if (overlaps) {
					reachable.push_back(c);
				}
			}
		}

		for (int it = 0; it < j.settings.iterations; it++) {
			Lanes3 a = lanes_load3(positions, 0);
			for (int p = 1; p < point_count; p++) {
				Lanes3 b = lanes_load3(positions, p);
				// Keep the segment's rest length; the root end stays put.
				const Lanes3 d = lanes_sub3(b, a);
				const Lanes length = lanes_sqrt(lanes_dot3(d, d));
				const Lanes factor = lanes_select(lanes_greater(length, tiny_length), lanes_div(lanes_sub(length, lanes_load(lengths + p * 4)), length), zero);
				const Lanes3 correction = lanes_scale3(d, factor);
				if (p == 1) {
					b = lanes_sub3(b, correction);
				} else {
					a = lanes_add3(a, lanes_scale3(correction, half));
					b = lanes_sub3(b, lanes_scale3(correction, half));
				}
				lanes_store3(positions, p - 1, a);
				// Pull toward the groomed shape: stiff near the root, loose at the tip.
				b = lanes_add3(b, lanes_scale3(lanes_sub3(lanes_load3(targets, p), b), lanes_all(p_stiffness[p])));
				if (p >= first_colliding) {
					for (const int c : reachable) {
						const MetaHumanHairCapsule &collider = j.colliders[c];
						Lanes3 center = lanes_all3(collider.a);
						const Vector3 axis = collider.b - collider.a;
						const float axis_squared = axis.length_squared();
						if (axis_squared >= 1e-10f) {
							const Lanes along = lanes_max(lanes_min(lanes_div(lanes_dot3(lanes_sub3(b, center), lanes_all3(axis)), lanes_all(axis_squared)), one), zero);
							center = lanes_add3(center, lanes_scale3(lanes_all3(axis), along));
						}
						const Lanes3 offset = lanes_sub3(b, center);
						const Lanes distance_squared = lanes_dot3(offset, offset);
						const Lanes radius = lanes_load(limits + (c * point_count + p) * 4);
						const Mask inside = lanes_both(lanes_greater(lanes_mul(radius, radius), distance_squared), lanes_greater(distance_squared, tiny_distance));
						if (!lanes_any(inside)) {
							continue;
						}
						const Lanes3 pushed = lanes_add3(center, lanes_scale3(offset, lanes_div(radius, lanes_sqrt(distance_squared))));
						b = Lanes3{ lanes_select(inside, pushed.x, b.x), lanes_select(inside, pushed.y, b.y), lanes_select(inside, pushed.z, b.z) };
					}
				}
				a = b;
				lanes_store3(positions, p, b);
			}
		}
	}

	for (int lane = 0; lane < 4; lane++) {
		const int base = p_guides[lane] * point_count;
		for (int p = 0; p < point_count; p++) {
			const int at = p * 12 + lane;
			j.positions[base + p] = Vector3(positions[at], positions[at + 4], positions[at + 8]);
			j.previous[base + p] = Vector3(previous[at], previous[at + 4], previous[at + 8]);
		}
	}
}

// The distance of every guide point from every collider as groomed: what a collider may push a
// point out to at the most. Worked out again only when the colliders' rest shapes change.
void _update_rest_distances(MetaHumanHairSimulator::Job &j) {
	const int capsules = j.colliders.size();
	const uint32_t total = j.point_count * j.guide_count;
	bool current = j.rest_distances.size() == total * capsules && j.rest_colliders.size() == (uint32_t)capsules * 2;
	for (int c = 0; c < capsules && current; c++) {
		current = j.rest_colliders[c * 2] == j.colliders[c].rest_a && j.rest_colliders[c * 2 + 1] == j.colliders[c].rest_b;
	}
	if (current) {
		return;
	}
	j.rest_colliders.resize(capsules * 2);
	for (int c = 0; c < capsules; c++) {
		j.rest_colliders[c * 2] = j.colliders[c].rest_a;
		j.rest_colliders[c * 2 + 1] = j.colliders[c].rest_b;
	}
	const Vector3 *rest = j.rest.ptr();
	j.rest_distances.resize(total * capsules);
	for (uint32_t i = 0; i < total; i++) {
		for (int c = 0; c < capsules; c++) {
			j.rest_distances[i * capsules + c] = (float)rest[i].distance_to(_closest_on_segment(rest[i], j.colliders[c].rest_a, j.colliders[c].rest_b));
		}
	}
}

// Guides whose roots lie together go through a block together, so that a block's bounds are small
// and miss most colliders. Guides do not touch each other, so their order changes no result.
struct GuideOrder {
	uint32_t code;
	int guide;
	bool operator<(const GuideOrder &p_other) const { return code == p_other.code ? guide < p_other.guide : code < p_other.code; }
};

void _order_guides(const PackedVector3Array &p_rest, int p_point_count, LocalVector<int> &r_order) {
	const int guide_count = p_rest.size() / p_point_count;
	AABB bounds;
	for (int g = 0; g < guide_count; g++) {
		if (g == 0) {
			bounds.position = p_rest[0];
		} else {
			bounds.expand_to(p_rest[g * p_point_count]);
		}
	}
	const real_t cell = MAX(bounds.get_longest_axis_size(), (real_t)1e-6) / 1023;
	LocalVector<GuideOrder> sorted;
	sorted.resize(guide_count);
	for (int g = 0; g < guide_count; g++) {
		const Vector3 at = (p_rest[g * p_point_count] - bounds.position) / cell;
		uint32_t code = 0;
		for (int bit = 9; bit >= 0; bit--) {
			for (int axis = 0; axis < 3; axis++) {
				code = (code << 1) | ((uint32_t(at[axis]) >> bit) & 1);
			}
		}
		sorted[g] = GuideOrder{ code, g };
	}
	sorted.sort();
	r_order.resize(guide_count);
	for (int g = 0; g < guide_count; g++) {
		r_order[g] = sorted[g].guide;
	}
}

// How strongly a point is pulled to its groomed shape, per iteration. A step p_ratio times as long as
// the settings' has to pull p_ratio squared times as far for the hair to swing at the same rate (the
// pull per step stands for a spring's (frequency x step)^2), here over all its iterations together.
float _iteration_pull(float p_stiffness, int p_iterations, float p_ratio) {
	const float pull = p_stiffness / p_iterations;
	if (p_ratio == 1.0f) {
		return pull;
	}
	const float left_per_step = Math::pow(CLAMP(1.0f - pull, 0.0f, 1.0f), (float)p_iterations);
	return 1.0f - Math::pow(left_per_step, p_ratio * p_ratio / p_iterations);
}

// The guides that are still simulated far off, and for each of the others the one of those it takes
// its movement from: the one most like it at the root, the middle and the tip.
void _choose_leaders(MetaHumanHairSimulator::Job &j) {
	if (j.leader_of.size() == (uint32_t)j.guide_count) {
		return;
	}
	const Vector3 *rest = j.rest.ptr();
	const int count = j.point_count;
	j.leaders.clear();
	j.followers.clear();
	j.leader_of.resize(j.guide_count);
	// Spread evenly over the head: every so many in the order that keeps neighbors together.
	for (int i = 0; i < j.guide_count; i++) {
		if (i % MetaHumanHairSimulator::LOD_GUIDE_STRIDE == 0) {
			j.leaders.push_back(j.order[i]);
			j.leader_of[j.order[i]] = j.order[i];
		} else {
			j.followers.push_back(j.order[i]);
		}
	}
	for (const int g : j.followers) {
		float best = INFINITY;
		for (const int leader : j.leaders) {
			float apart = 0.0f;
			for (const int p : { 0, count / 2, count - 1 }) {
				apart += rest[g * count + p].distance_squared_to(rest[leader * count + p]);
			}
			if (apart < best) {
				best = apart;
				j.leader_of[g] = leader;
			}
		}
	}
}

// Steps the guides given.
void _solve(MetaHumanHairSimulator::Job &j, float p_scale, const LocalVector<int> &p_guides) {
	if (j.steps <= 0) {
		return;
	}
	const int point_count = j.point_count;
	const int capsules = j.colliders.size();
	_update_rest_distances(j);

	LocalVector<real_t> stiffness;
	stiffness.resize(point_count);
	for (int p = 1; p < point_count; p++) {
		const float t = float(p) / (point_count - 1);
		stiffness[p] = _iteration_pull(Math::lerp(j.settings.root_stiffness, j.settings.tip_stiffness, Math::sqrt(t)), j.settings.iterations, j.step_ratio);
	}
	LocalVector<CapsuleBounds> bounds;
	bounds.resize(capsules);
	for (int c = 0; c < capsules; c++) {
		const MetaHumanHairCapsule &collider = j.colliders[c];
		const Vector3 radius = Vector3(1, 1, 1) * ((collider.radius + j.margin) * p_scale);
		bounds[c].low = collider.a.min(collider.b) - radius;
		bounds[c].high = collider.a.max(collider.b) + radius;
	}
	j.scratch.resize(point_count * (40 + 4 * capsules));

	const int count = p_guides.size();
	for (int first = 0; first < count; first += 4) {
		int guides[4];
		for (int lane = 0; lane < 4; lane++) {
			guides[lane] = p_guides[MIN(first + lane, count - 1)];
		}
		_solve_block(j, guides, p_scale, stiffness.ptr(), bounds.ptr(), j.scratch.ptr());
	}
}

void _segment_lengths(const PackedVector3Array &p_rest, int p_point_count, LocalVector<float> &r_lengths) {
	r_lengths.resize(p_rest.size());
	for (int i = 0; i < p_rest.size(); i++) {
		r_lengths[i] = (i % p_point_count) == 0 ? 0.0f : p_rest[i].distance_to(p_rest[i - 1]);
	}
}

// Rows padded to 32 texels (256 bytes of RGBA16F): WebGPU copies need 256-byte row pitches, and
// narrower rows are uploaded in many pieces.
int _texture_width(int p_point_count) {
	return ((MAX(p_point_count, 1) + 31) / 32) * 32;
}

// The colliders in the rest pose.
LocalVector<MetaHumanHairCapsule> _rest_colliders(const MetaHumanHairSimulation &p_simulation, const Vector<Transform3D> &p_bone_rests) {
	const PackedInt32Array bones = p_simulation.get_collider_bones();
	const PackedVector3Array offsets = p_simulation.get_collider_offsets();
	const PackedVector3Array tails = p_simulation.get_collider_tails();
	const PackedFloat32Array radii = p_simulation.get_collider_radii();
	LocalVector<MetaHumanHairCapsule> colliders;
	for (int c = 0; c < bones.size() && c < offsets.size() && c < radii.size(); c++) {
		if (bones[c] < 0 || bones[c] >= p_bone_rests.size()) {
			continue;
		}
		MetaHumanHairCapsule capsule;
		capsule.rest_a = p_bone_rests[bones[c]].xform(offsets[c]);
		capsule.rest_b = p_bone_rests[bones[c]].xform(c < tails.size() ? tails[c] : offsets[c]);
		capsule.a = capsule.rest_a;
		capsule.b = capsule.rest_b;
		capsule.radius = radii[c];
		colliders.push_back(capsule);
	}
	return colliders;
}

} // namespace

// Simulation data ----------------------------------------------------------------------------------

void MetaHumanHairSimulation::set_point_count(int p_count) {
	point_count = MAX(p_count, 2);
	emit_changed();
}

int MetaHumanHairSimulation::get_point_count() const {
	return point_count;
}

int MetaHumanHairSimulation::get_guide_count() const {
	return rest_points.size() / point_count;
}

void MetaHumanHairSimulation::set_rest_points(const PackedVector3Array &p_points) {
	rest_points = p_points;
	emit_changed();
}

PackedVector3Array MetaHumanHairSimulation::get_rest_points() const {
	return rest_points;
}

void MetaHumanHairSimulation::set_root_bones(const PackedInt32Array &p_bones) {
	root_bones = p_bones;
}

PackedInt32Array MetaHumanHairSimulation::get_root_bones() const {
	return root_bones;
}

void MetaHumanHairSimulation::set_root_weights(const PackedFloat32Array &p_weights) {
	root_weights = p_weights;
}

PackedFloat32Array MetaHumanHairSimulation::get_root_weights() const {
	return root_weights;
}

void MetaHumanHairSimulation::set_collider_bones(const PackedInt32Array &p_bones) {
	revision++;
	collider_bones = p_bones;
}

PackedInt32Array MetaHumanHairSimulation::get_collider_bones() const {
	return collider_bones;
}

void MetaHumanHairSimulation::set_collider_offsets(const PackedVector3Array &p_offsets) {
	revision++;
	collider_offsets = p_offsets;
}

PackedVector3Array MetaHumanHairSimulation::get_collider_offsets() const {
	return collider_offsets;
}

void MetaHumanHairSimulation::set_collider_radii(const PackedFloat32Array &p_radii) {
	revision++;
	collider_radii = p_radii;
}

PackedFloat32Array MetaHumanHairSimulation::get_collider_radii() const {
	return collider_radii;
}

void MetaHumanHairSimulation::set_collider_tails(const PackedVector3Array &p_tails) {
	revision++;
	collider_tails = p_tails;
}

PackedVector3Array MetaHumanHairSimulation::get_collider_tails() const {
	return collider_tails;
}

void MetaHumanHairSimulation::set_collision_margin(float p_margin) {
	revision++;
	collision_margin = MAX(p_margin, 0.0f);
}

float MetaHumanHairSimulation::get_collision_margin() const {
	return collision_margin;
}

void MetaHumanHairSimulation::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_point_count", "count"), &MetaHumanHairSimulation::set_point_count);
	ClassDB::bind_method(D_METHOD("get_point_count"), &MetaHumanHairSimulation::get_point_count);
	ClassDB::bind_method(D_METHOD("get_guide_count"), &MetaHumanHairSimulation::get_guide_count);
	ClassDB::bind_method(D_METHOD("set_rest_points", "points"), &MetaHumanHairSimulation::set_rest_points);
	ClassDB::bind_method(D_METHOD("get_rest_points"), &MetaHumanHairSimulation::get_rest_points);
	ClassDB::bind_method(D_METHOD("set_root_bones", "bones"), &MetaHumanHairSimulation::set_root_bones);
	ClassDB::bind_method(D_METHOD("get_root_bones"), &MetaHumanHairSimulation::get_root_bones);
	ClassDB::bind_method(D_METHOD("set_root_weights", "weights"), &MetaHumanHairSimulation::set_root_weights);
	ClassDB::bind_method(D_METHOD("get_root_weights"), &MetaHumanHairSimulation::get_root_weights);
	ClassDB::bind_method(D_METHOD("set_collider_bones", "bones"), &MetaHumanHairSimulation::set_collider_bones);
	ClassDB::bind_method(D_METHOD("get_collider_bones"), &MetaHumanHairSimulation::get_collider_bones);
	ClassDB::bind_method(D_METHOD("set_collider_offsets", "offsets"), &MetaHumanHairSimulation::set_collider_offsets);
	ClassDB::bind_method(D_METHOD("get_collider_offsets"), &MetaHumanHairSimulation::get_collider_offsets);
	ClassDB::bind_method(D_METHOD("set_collider_tails", "tails"), &MetaHumanHairSimulation::set_collider_tails);
	ClassDB::bind_method(D_METHOD("get_collider_tails"), &MetaHumanHairSimulation::get_collider_tails);
	ClassDB::bind_method(D_METHOD("set_collision_margin", "margin"), &MetaHumanHairSimulation::set_collision_margin);
	ClassDB::bind_method(D_METHOD("get_collision_margin"), &MetaHumanHairSimulation::get_collision_margin);
	ClassDB::bind_method(D_METHOD("set_collider_radii", "radii"), &MetaHumanHairSimulation::set_collider_radii);
	ClassDB::bind_method(D_METHOD("get_collider_radii"), &MetaHumanHairSimulation::get_collider_radii);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "point_count", PROPERTY_HINT_RANGE, "2,64,1"), "set_point_count", "get_point_count");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "rest_points", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_rest_points", "get_rest_points");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "root_bones", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_root_bones", "get_root_bones");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "root_weights", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_root_weights", "get_root_weights");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "collider_bones"), "set_collider_bones", "get_collider_bones");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "collider_offsets"), "set_collider_offsets", "get_collider_offsets");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "collider_tails"), "set_collider_tails", "get_collider_tails");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "collider_radii", PROPERTY_HINT_NONE, "suffix:m"), "set_collider_radii", "get_collider_radii");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "collision_margin", PROPERTY_HINT_RANGE, "0,0.1,0.001,suffix:m"), "set_collision_margin", "get_collision_margin");
}

// Simulator ------------------------------------------------------------------------------------------

void MetaHumanHairSimulator::run_job(void *p_job) {
	Job &j = *static_cast<Job *>(p_job);
	const int point_count = j.point_count;
	const int total = point_count * j.guide_count;
	const Vector3 *rest = j.rest.ptr();

	// Far off, only the leaders are stepped and the others take their movement (j.follow 1). In
	// between, all are stepped and the followers are drawn part of the way to their leaders.
	const bool leaders_only = j.follow >= 1.0f;
	if (j.follow > 0.0f) {
		_choose_leaders(j);
	}
	const LocalVector<int> &stepped = leaders_only ? j.leaders : j.order;

	// Where skinning alone puts each guide: its root binding's blend of bone transforms.
	j.guide_transforms.resize(j.guide_count);
	j.targets.resize(total);
	for (const int g : stepped) {
		Transform3D blend;
		blend.basis = Basis(Vector3(), Vector3(), Vector3());
		float total_weight = 0.0;
		for (int k = 0; k < 4; k++) {
			const float w = j.root_weights[g * 4 + k];
			if (w <= 0.0f) {
				continue;
			}
			const Transform3D &m = j.skin[j.root_bones[g * 4 + k]];
			blend.basis.rows[0] += m.basis.rows[0] * w;
			blend.basis.rows[1] += m.basis.rows[1] * w;
			blend.basis.rows[2] += m.basis.rows[2] * w;
			blend.origin += m.origin * w;
			total_weight += w;
		}
		if (total_weight <= 0.0f) {
			blend = Transform3D();
		}
		j.guide_transforms[g] = j.skeleton_global * blend;
		for (int p = 0; p < point_count; p++) {
			j.targets[g * point_count + p] = j.guide_transforms[g].xform(rest[g * point_count + p]);
		}
	}

	// A groom is modeled as it hangs, so gravity is already in its shape: only the difference between
	// the gravity now and the gravity it was groomed under (down, in the space of the guide's root)
	// moves it. At rest that is nothing; tilted, the hair swings toward the world's down.
	const real_t gravity = j.settings.gravity.length();
	j.accelerations.resize(j.guide_count);
	for (const int g : stepped) {
		const Vector3 groomed_down = j.guide_transforms[g].basis.xform(Vector3(0, -1, 0)).normalized();
		j.accelerations[g] = j.settings.gravity - groomed_down * gravity + j.wind;
	}

	if (j.restore || j.positions.size() != (uint32_t)total) {
		j.positions.resize(total);
		j.previous.resize(total);
		for (const int g : stepped) {
			for (int i = g * point_count; i < (g + 1) * point_count; i++) {
				j.positions[i] = j.targets[i];
				j.previous[i] = j.positions[i];
			}
		}
	} else {
		if (j.carry) {
			for (int i = 0; i < total; i++) {
				j.positions[i] = j.carry_transform.xform(j.positions[i]);
				j.previous[i] = j.carry_transform.xform(j.previous[i]);
			}
		}
		// The speed is kept in the last step's movement: a step of another length moves farther or less.
		if (j.step_ratio != j.state_ratio) {
			const float longer = j.step_ratio / j.state_ratio;
			for (int i = 0; i < total; i++) {
				j.previous[i] = j.positions[i] - (j.positions[i] - j.previous[i]) * longer;
			}
		}
		// Followers about to be stepped again start where their leaders have taken them.
		if (!leaders_only && j.followers_stale) {
			for (const int g : j.followers) {
				const int from = j.leader_of[g] * point_count;
				for (int p = 0; p < point_count; p++) {
					const int i = g * point_count + p;
					j.positions[i] = j.targets[i] + (j.positions[from + p] - j.targets[from + p]);
					j.previous[i] = j.targets[i] + (j.previous[from + p] - j.targets[from + p]);
				}
			}
		}
	}
	j.state_ratio = j.step_ratio;
	j.followers_stale = leaders_only;

	const float scale = Math::pow(Math::abs((float)j.skeleton_global.basis.determinant()), 1.0f / 3.0f);
	_solve(j, scale, stepped);
	float movement_squared = 0.0;
	for (const int g : stepped) {
		for (int i = g * point_count; i < (g + 1) * point_count; i++) {
			movement_squared = MAX(movement_squared, (float)j.positions[i].distance_squared_to(j.previous[i]));
		}
	}
	// 10 micrometres a step: a millimetre a second.
	j.still = movement_squared < 1e-10f;

	const int width = _texture_width(point_count);
	PackedByteArray bytes;
	bytes.resize_initialized(width * j.guide_count * 8);
	uint16_t *texels = reinterpret_cast<uint16_t *>(bytes.ptrw());
	const Basis to_skeleton = j.skeleton_global.basis.inverse();
	float max_offset = 0.0;
	float sum = 0.0;
	// The offset in skeleton space: that is the space the meshes' VERTEX is in.
	const auto offset_of = [&](int p_point) { return to_skeleton.xform(j.positions[p_point] - j.targets[p_point]); };
	const auto write = [&](int p_guide, int p_point, const Vector3 &p_offset) {
		const float length = p_offset.length();
		max_offset = MAX(max_offset, length);
		sum += length;
		// Below a tenth of a millimetre is rounding, and would upload the texture for nothing.
		if (length < 1e-4f) {
			return;
		}
		uint16_t *texel = texels + (p_guide * width + p_point) * 4;
		texel[0] = Math::make_half_float(p_offset.x);
		texel[1] = Math::make_half_float(p_offset.y);
		texel[2] = Math::make_half_float(p_offset.z);
	};
	if (leaders_only) {
		// A follower's row is its leader's.
		LocalVector<float> row_sum;
		row_sum.resize(j.guide_count);
		for (const int g : j.leaders) {
			const float before = sum;
			for (int p = 0; p < point_count; p++) {
				write(g, p, offset_of(g * point_count + p));
			}
			row_sum[g] = sum - before;
		}
		for (const int g : j.followers) {
			const int leader = j.leader_of[g];
			memcpy(texels + g * width * 4, texels + leader * width * 4, width * 8);
			sum += row_sum[leader];
		}
	} else {
		for (int g = 0; g < j.guide_count; g++) {
			const int leader = j.follow > 0.0f ? j.leader_of[g] : g;
			for (int p = 0; p < point_count; p++) {
				const Vector3 own = offset_of(g * point_count + p);
				write(g, p, leader == g ? own : own.lerp(offset_of(leader * point_count + p), j.follow));
			}
		}
	}
	j.max_offset = max_offset;
	j.mean_offset = total > 0 ? sum / total : 0.0f;
	j.offsets_changed = j.offsets != bytes;
	j.offsets = bytes;
}

void MetaHumanHairSimulator::prepare_job(Job &r_job) {
	_segment_lengths(r_job.rest, r_job.point_count, r_job.segment_lengths);
	_order_guides(r_job.rest, r_job.point_count, r_job.order);
	r_job.rest_distances.clear();
	r_job.rest_colliders.clear();
	r_job.leader_of.clear();
	r_job.followers_stale = false;
}

void MetaHumanHairSimulator::_initialize(Skeleton3D *p_skeleton) {
	const int point_count = simulation->get_point_count();
	const int guide_count = simulation->get_guide_count();
	const PackedVector3Array rest = simulation->get_rest_points();
	const PackedInt32Array bones = simulation->get_root_bones();
	const PackedFloat32Array weights = simulation->get_root_weights();
	const int bone_count = p_skeleton->get_bone_count();

	job = Job();
	job.point_count = point_count;
	job.guide_count = guide_count;
	job.rest = rest;
	job.rest.resize(point_count * guide_count);
	prepare_job(job);
	job.root_bones.resize(guide_count * 4);
	job.root_weights.resize(guide_count * 4);

	used_bones.clear();
	used_rest_inverse.clear();
	HashMap<int, int> compact;
	LocalVector<float> bone_weight;
	for (int i = 0; i < guide_count * 4; i++) {
		const int bone = i < bones.size() ? bones[i] : -1;
		const float w = i < weights.size() ? weights[i] : 0.0f;
		job.root_bones[i] = 0;
		job.root_weights[i] = 0.0f;
		if (bone < 0 || bone >= bone_count || w <= 0.0f) {
			continue;
		}
		if (!compact.has(bone)) {
			compact.insert(bone, used_bones.size());
			used_bones.push_back(bone);
			used_rest_inverse.push_back(p_skeleton->get_bone_global_rest(bone).affine_inverse());
			bone_weight.push_back(0.0f);
		}
		const int index = compact[bone];
		job.root_bones[i] = index;
		job.root_weights[i] = w;
		bone_weight[index] += w;
	}
	center_bone = -1;
	for (uint32_t i = 0; i < used_bones.size(); i++) {
		if (center_bone < 0 || bone_weight[i] > bone_weight[center_bone]) {
			center_bone = i;
		}
	}

	AABB bounds;
	for (int i = 0; i < job.rest.size(); i++) {
		if (i == 0) {
			bounds.position = job.rest[0];
		} else {
			bounds.expand_to(job.rest[i]);
		}
	}
	rest_center = bounds.get_center();
	// Room for the hair to swing.
	rest_radius = bounds.size.length() * 0.5f + 0.1f;

	// Rows of zeros: the groomed shape.
	job.offsets.resize_initialized(_texture_width(point_count) * guide_count * 8);
	if (uploaded != job.offsets) {
		_upload(job.offsets);
	}
	accumulated = 0.0;
	still_runs = 0;
	restore_pending = true;
	teleport_pending = false;
	initialized = true;
}

void MetaHumanHairSimulator::_finish_task() {
	if (task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task);
		task = WorkerThreadPool::INVALID_TASK_ID;
		steps_run += job.steps;
		// A run with no steps (a frame shorter than one) says nothing about whether the hair rests.
		if (!job.still || job.offsets_changed) {
			still_runs = 0;
		} else if (job.steps > 0) {
			still_runs++;
		}
	}
}

// Takes the finished run's result: the texture.
void MetaHumanHairSimulator::_collect() {
	_finish_task();
	if (job.offsets.ptr() != uploaded.ptr() && job.offsets != uploaded) {
		_upload(job.offsets);
	}
}

void MetaHumanHairSimulator::_upload(const PackedByteArray &p_texels) {
	uploaded = p_texels;
	if (offset_image.is_null() || p_texels.size() != offset_image->get_width() * offset_image->get_height() * 8) {
		return;
	}
	offset_image->set_data(offset_image->get_width(), offset_image->get_height(), false, Image::FORMAT_RGBAH, p_texels);
	offset_texture->update(offset_image);
	uploads++;
}

// How far the camera's view makes the hair look: its distance through a 75 degree lens in a view
// 1080 pixels high, as MetaHumanRig measures its levels of detail. 0 with no camera to go by.
float MetaHumanHairSimulator::_screen_distance(const Vector3 &p_center) const {
	// The editor looks through its own cameras, not the scene's.
	if (Engine::get_singleton()->is_editor_hint() || !is_inside_tree()) {
		return 0.0f;
	}
	const Camera3D *camera = get_viewport()->get_camera_3d();
	if (!camera) {
		return 0.0f;
	}
	const float distance = camera->get_global_transform().origin.distance_to(p_center);
	const float height = get_viewport()->get_camera_rect_size().height;
	if (camera->get_projection() != Camera3D::PROJECTION_PERSPECTIVE || height < 1.0f) {
		return distance;
	}
	const float focal = Math::abs((float)camera->get_camera_projection().columns[1][1]);
	return focal > 0.0f ? distance / focal / Math::tan(Math::deg_to_rad(37.5f)) * (1080.0f / height) : distance;
}

bool MetaHumanHairSimulator::_is_seen(const Vector3 &p_center, float p_radius) const {
	if (hair_meshes.size() > 0) {
		bool visible = false;
		for (int i = 0; i < hair_meshes.size() && !visible; i++) {
			const MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(get_node_or_null(hair_meshes[i]));
			visible = mesh && mesh->is_visible_in_tree();
		}
		if (!visible) {
			return false;
		}
	}
	// The editor looks through its own cameras, not the scene's.
	if (Engine::get_singleton()->is_editor_hint() || !is_inside_tree()) {
		return true;
	}
	const Camera3D *camera = get_viewport()->get_camera_3d();
	if (!camera) {
		return true;
	}
	// A margin once seen, so that standing at the limit does not flicker between the two.
	const float margin = unseen ? 0.0f : 0.25f;
	if (simulation_distance > 0.0f && camera->get_global_transform().origin.distance_to(p_center) > simulation_distance + margin) {
		return false;
	}
	if (cull_off_screen) {
		for (const Plane &plane : camera->get_frustum()) {
			if (plane.distance_to(p_center) > p_radius + margin) {
				return false;
			}
		}
	}
	return true;
}

void MetaHumanHairSimulator::_bind_slot(MeshInstance3D *p_mesh, int p_surface) {
	Binding *binding = nullptr;
	for (Binding &b : bindings) {
		if (b.mesh == p_mesh->get_instance_id() && b.surface == p_surface) {
			binding = &b;
			break;
		}
	}
	const Ref<Material> current = p_surface < 0 ? p_mesh->get_material_override() : p_mesh->get_surface_override_material(p_surface);
	if (binding && current.is_valid() && current == binding->copy) {
		return;
	}
	const Ref<Material> source = p_surface < 0 ? current : p_mesh->get_active_material(p_surface);
	const Ref<ShaderMaterial> shader_material = source;
	// Not a shader material: nothing can read the offsets (and nothing to redo next frame).
	if (shader_material.is_null()) {
		return;
	}
	// Each mesh gets its own copies of its materials, so two characters sharing the imported
	// scene do not share one offset texture.
	Ref<ShaderMaterial> own = shader_material->duplicate();
	own->set_shader_parameter("guide_offsets", offset_texture);
	own->set_shader_parameter("guide_point_count", simulation->get_point_count());
	if (!binding) {
		bindings.push_back(Binding());
		binding = &bindings[bindings.size() - 1];
		binding->mesh = p_mesh->get_instance_id();
		binding->surface = p_surface;
	}
	binding->replaced = current;
	binding->copy = own;
	if (p_surface < 0) {
		p_mesh->set_material_override(own);
	} else {
		p_mesh->set_surface_override_material(p_surface, own);
	}
}

// Every frame: a material the game has put on a hair mesh since last time is copied in turn.
void MetaHumanHairSimulator::_update_materials() {
	if (!materials_bound) {
		materials_bound = true;
		const int width = _texture_width(simulation->get_point_count());
		const int height = MAX(simulation->get_guide_count(), 1);
		offset_image = Image::create_empty(width, height, false, Image::FORMAT_RGBAH);
		offset_texture = ImageTexture::create_from_image(offset_image);
		uploaded.resize_initialized(width * height * 8);
		uploaded.fill(0);
	}
	for (int i = 0; i < hair_meshes.size(); i++) {
		MeshInstance3D *mesh_instance = Object::cast_to<MeshInstance3D>(get_node_or_null(hair_meshes[i]));
		if (!mesh_instance || mesh_instance->get_mesh().is_null()) {
			continue;
		}
		if (mesh_instance->get_material_override().is_valid()) {
			_bind_slot(mesh_instance, -1);
			continue;
		}
		const int surfaces = mesh_instance->get_mesh()->get_surface_count();
		for (int s = 0; s < surfaces; s++) {
			_bind_slot(mesh_instance, s);
		}
	}
}

void MetaHumanHairSimulator::_unbind_materials() {
	for (const Binding &binding : bindings) {
		MeshInstance3D *mesh = ObjectDB::get_instance<MeshInstance3D>(binding.mesh);
		if (!mesh) {
			continue;
		}
		if (binding.surface < 0) {
			if (mesh->get_material_override() == binding.copy) {
				mesh->set_material_override(binding.replaced);
			}
		} else if (binding.surface < mesh->get_surface_override_material_count() && mesh->get_surface_override_material(binding.surface) == binding.copy) {
			mesh->set_surface_override_material(binding.surface, binding.replaced);
		}
	}
	bindings.clear();
}

void MetaHumanHairSimulator::rebind_materials() {
	_unbind_materials();
	if (materials_bound && simulation.is_valid()) {
		_update_materials();
	}
}

bool MetaHumanHairSimulator::is_modification_unchanged(double p_delta) {
	const Skeleton3D *skeleton = get_skeleton();
	if (!skeleton || simulation.is_null() || simulation->get_guide_count() == 0) {
		return true;
	}
	if (!initialized || task != WorkerThreadPool::INVALID_TASK_ID) {
		return false;
	}
	if (!simulating) {
		return holding_groom;
	}
	const Vector3 center = submitted_center.origin;
	const float radius = rest_radius * Math::pow(Math::abs((float)submitted_skeleton.basis.determinant()), 1.0f / 3.0f);
	if (skeleton->get_global_transform() != submitted_skeleton || simulation->get_revision() != simulation_revision || teleport_pending) {
		return false;
	}
	// Out of sight it stays as it is until the camera finds it again.
	if (unseen) {
		return !_is_seen(center, radius);
	}
	if (!rested || dirty || restore_pending || !_is_seen(center, radius)) {
		return false;
	}
	const float screen_distance = lod_distance > 0.0f ? _screen_distance(center) : 0.0f;
	const bool far_off = lod_distance > 0.0f && screen_distance > lod_distance * (reduced ? 0.95f : 1.05f);
	return far_off == reduced && blend == (reduced ? 1.0f : 0.0f);
}

void MetaHumanHairSimulator::skip_modification(double p_delta) {
	// A mesh or material swapped under the hair is bound as before.
	if (simulation.is_valid() && simulation->get_guide_count() > 0) {
		_update_materials();
	}
}

void MetaHumanHairSimulator::_process_modification(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	if (!skeleton || simulation.is_null() || simulation->get_guide_count() == 0) {
		return;
	}
	_update_materials();
	rested = false;
	simulation_revision = simulation->get_revision();
	// A run still going is left alone: the frame never waits for the hair.
	const bool busy = task != WorkerThreadPool::INVALID_TASK_ID && !WorkerThreadPool::get_singleton()->is_task_completed(task);
	// The level of detail is decided on what the last update saw.
	const int full_substeps = MAX(settings.substeps, 1);
	const int substeps = reduced ? MAX(full_substeps / 2, 1) : full_substeps;
	const float fixed_step = 1.0f / (60.0f * substeps);
	if (!simulating) {
		// The groomed shape is the offsets at zero: nothing to work out until it is switched on again.
		accumulated = 0.0;
		if (!busy) {
			_finish_task();
			if (!initialized) {
				_initialize(skeleton);
			}
			if (!holding_groom) {
				_hold_groom();
			}
		}
		return;
	}
	holding_groom = false;
	{
		// A fixed step: the solver's rest sag depends on the step size (gravity enters as step²), so a
		// varying one would drift from the groomed shape and behave differently per frame rate. At most
		// one sixtieth of a second is caught up a frame: what a slow frame or a hitch owes beyond that
		// is dropped, so that the hair never makes the next frame slower.
		accumulated = MIN(accumulated + (float)p_delta, fixed_step * substeps);
		blend = Math::move_toward(blend, reduced ? 1.0f : 0.0f, (float)p_delta / LOD_BLEND_TIME);
	}
	if (busy) {
		return;
	}
	_collect();
	if (!initialized) {
		_initialize(skeleton);
		dirty = true;
	}

	const Transform3D skeleton_global = skeleton->get_global_transform();
	const int bone_count = skeleton->get_bone_count();
	LocalVector<Transform3D> skin;
	skin.resize(used_bones.size());
	for (uint32_t i = 0; i < used_bones.size(); i++) {
		skin[i] = used_bones[i] < bone_count ? skeleton->get_bone_global_pose(used_bones[i]) * used_rest_inverse[i] : Transform3D();
	}
	Transform3D center = skeleton_global * (center_bone >= 0 ? skin[center_bone] : Transform3D()) * Transform3D(Basis(), rest_center);
	const float scale = Math::pow(Math::abs((float)skeleton_global.basis.determinant()), 1.0f / 3.0f);

	if (!_is_seen(center.origin, rest_radius * scale)) {
		if (!unseen) {
			// Shown again, it starts from the groomed shape.
			unseen = true;
			_hold_groom();
		}
		restore_pending = true;
		accumulated = 0.0;
		return;
	}
	unseen = false;

	// The level of detail, with a margin so that standing at the limit does not flicker between the two.
	const float screen_distance = lod_distance > 0.0f ? _screen_distance(center.origin) : 0.0f;
	reduced = lod_distance > 0.0f && screen_distance > lod_distance * (reduced ? 0.95f : 1.05f);
	if (restore_pending) {
		// Nothing to blend from in hair that starts from its groomed shape.
		blend = reduced ? 1.0f : 0.0f;
	}

	// A jump no movement makes in one frame: carry the hair instead of dragging it across.
	bool carry = false;
	if (!restore_pending) {
		const bool jumped = teleport_distance > 0.0f && center.origin.distance_to(submitted_center.origin) > teleport_distance;
		const bool turned = teleport_angle > 0.0f && center.basis.get_rotation_quaternion().angle_to(submitted_center.basis.get_rotation_quaternion()) > teleport_angle;
		carry = teleport_pending || jumped || turned;
	}

	const PackedInt32Array collider_bones = simulation->get_collider_bones();
	LocalVector<MetaHumanHairCapsule> colliders;
	{
		Vector<Transform3D> rests;
		rests.resize(bone_count);
		for (int c = 0; c < collider_bones.size(); c++) {
			if (collider_bones[c] >= 0 && collider_bones[c] < bone_count) {
				rests.write[collider_bones[c]] = skeleton->get_bone_global_rest(collider_bones[c]);
			}
		}
		colliders = _rest_colliders(**simulation, rests);
		const PackedVector3Array offsets = simulation->get_collider_offsets();
		const PackedVector3Array tails = simulation->get_collider_tails();
		uint32_t n = 0;
		for (int c = 0; c < collider_bones.size() && c < offsets.size() && c < simulation->get_collider_radii().size(); c++) {
			if (collider_bones[c] < 0 || collider_bones[c] >= bone_count) {
				continue;
			}
			const Transform3D pose = skeleton_global * skeleton->get_bone_global_pose(collider_bones[c]);
			colliders[n].a = pose.xform(offsets[c]);
			colliders[n].b = pose.xform(c < tails.size() ? tails[c] : offsets[c]);
			n++;
		}
	}

	bool moved = dirty || restore_pending || carry || blend != job.follow || !skeleton_global.is_equal_approx(submitted_skeleton) ||
			skin.size() != submitted_skin.size() || colliders.size() != submitted_colliders.size();
	for (uint32_t i = 0; i < skin.size() && !moved; i++) {
		moved = !skin[i].is_equal_approx(submitted_skin[i]);
	}
	for (uint32_t i = 0; i < colliders.size() && !moved; i++) {
		moved = !colliders[i].a.is_equal_approx(submitted_colliders[i].a) || !colliders[i].b.is_equal_approx(submitted_colliders[i].b) || colliders[i].radius != submitted_colliders[i].radius;
	}
	// The level may just have changed: the step is the new one's from here on.
	const int substeps_now = reduced ? MAX(full_substeps / 2, 1) : full_substeps;
	const float step_now = 1.0f / (60.0f * substeps_now);
	const int steps = MIN(int(accumulated / step_now + 1e-4f), substeps_now);
	// Far off, a frame too short for a step keeps the hair as it was drawn.
	if (reduced && steps == 0 && !restore_pending && !carry && blend == job.follow) {
		return;
	}
	// Nothing moved and the hair has come to rest: there is nothing to work out.
	if (!moved && still_runs >= 5) {
		accumulated = 0.0;
		rested = true;
		return;
	}
	if (moved) {
		still_runs = 0;
	}
	accumulated = CLAMP(accumulated - steps * step_now, 0.0f, step_now * substeps_now);

	job.settings = settings;
	job.settings.substeps = substeps_now;
	job.step_ratio = float(full_substeps) / substeps_now;
	job.follow = blend;
	job.wind = wind;
	job.skeleton_global = skeleton_global;
	job.margin = simulation->get_collision_margin();
	job.steps = steps;
	job.restore = restore_pending;
	job.carry = carry;
	if (carry) {
		job.carry_transform = center * submitted_center.affine_inverse();
	}
	submitted_center = center;
	submitted_skeleton = skeleton_global;
	submitted_skin = skin;
	submitted_colliders = colliders;
	job.skin = skin;
	job.colliders = colliders;
	restore_pending = false;
	teleport_pending = false;
	dirty = false;
	runs_submitted++;
	task = WorkerThreadPool::get_singleton()->add_native_task(&MetaHumanHairSimulator::run_job, &job, true, "MetaHuman hair");
}

// Draws the hair as groomed: the offsets at zero.
void MetaHumanHairSimulator::_hold_groom() {
	job.offsets.fill(0);
	job.max_offset = 0.0;
	job.mean_offset = 0.0;
	if (uploaded != job.offsets) {
		_upload(job.offsets);
	}
	holding_groom = true;
	restore_pending = true;
}

void MetaHumanHairSimulator::_reset_state() {
	_finish_task();
	reduced = false;
	blend = 0.0f;
	initialized = false;
	holding_groom = false;
	unseen = false;
	dirty = true;
}

void MetaHumanHairSimulator::reset() {
	_finish_task();
	accumulated = 0.0;
	// The groomed shape now, not after the next run.
	_hold_groom();
}

void MetaHumanHairSimulator::teleport() {
	teleport_pending = true;
}

float MetaHumanHairSimulator::get_max_offset() const {
	const_cast<MetaHumanHairSimulator *>(this)->_finish_task();
	return job.max_offset;
}

float MetaHumanHairSimulator::get_mean_offset() const {
	const_cast<MetaHumanHairSimulator *>(this)->_finish_task();
	return job.mean_offset;
}

void MetaHumanHairSimulator::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE) {
		_reset_state();
	} else if (p_what == NOTIFICATION_EXIT_TREE) {
		_finish_task();
	}
}

MetaHumanHairSimulator::~MetaHumanHairSimulator() {
	_finish_task();
}

void MetaHumanHairSimulator::set_simulation(const Ref<MetaHumanHairSimulation> &p_simulation) {
	_reset_state();
	_unbind_materials();
	materials_bound = false;
	simulation = p_simulation;
}

Ref<MetaHumanHairSimulation> MetaHumanHairSimulator::get_simulation() const {
	return simulation;
}

void MetaHumanHairSimulator::set_hair_meshes(const TypedArray<NodePath> &p_meshes) {
	_unbind_materials();
	hair_meshes = p_meshes;
	dirty = true;
}

TypedArray<NodePath> MetaHumanHairSimulator::get_hair_meshes() const {
	return hair_meshes;
}

void MetaHumanHairSimulator::set_simulating(bool p_simulating) {
	simulating = p_simulating;
	dirty = true;
}

bool MetaHumanHairSimulator::is_simulating() const {
	return simulating;
}

void MetaHumanHairSimulator::set_gravity(const Vector3 &p_gravity) {
	settings.gravity = p_gravity;
	dirty = true;
}

Vector3 MetaHumanHairSimulator::get_gravity() const {
	return settings.gravity;
}

void MetaHumanHairSimulator::set_wind(const Vector3 &p_wind) {
	wind = p_wind;
	dirty = true;
}

Vector3 MetaHumanHairSimulator::get_wind() const {
	return wind;
}

void MetaHumanHairSimulator::set_damping(float p_damping) {
	settings.damping = p_damping;
	dirty = true;
}

float MetaHumanHairSimulator::get_damping() const {
	return settings.damping;
}

void MetaHumanHairSimulator::set_root_stiffness(float p_stiffness) {
	settings.root_stiffness = p_stiffness;
	dirty = true;
}

float MetaHumanHairSimulator::get_root_stiffness() const {
	return settings.root_stiffness;
}

void MetaHumanHairSimulator::set_tip_stiffness(float p_stiffness) {
	settings.tip_stiffness = p_stiffness;
	dirty = true;
}

float MetaHumanHairSimulator::get_tip_stiffness() const {
	return settings.tip_stiffness;
}

void MetaHumanHairSimulator::set_substeps(int p_substeps) {
	settings.substeps = CLAMP(p_substeps, 1, 16);
	dirty = true;
}

int MetaHumanHairSimulator::get_substeps() const {
	return settings.substeps;
}

void MetaHumanHairSimulator::set_iterations(int p_iterations) {
	settings.iterations = CLAMP(p_iterations, 1, 16);
	dirty = true;
}

int MetaHumanHairSimulator::get_iterations() const {
	return settings.iterations;
}

void MetaHumanHairSimulator::set_simulation_distance(float p_distance) {
	simulation_distance = MAX(p_distance, 0.0f);
}

float MetaHumanHairSimulator::get_simulation_distance() const {
	return simulation_distance;
}

void MetaHumanHairSimulator::set_lod_distance(float p_distance) {
	lod_distance = MAX(p_distance, 0.0f);
	dirty = true;
}

float MetaHumanHairSimulator::get_lod_distance() const {
	return lod_distance;
}

void MetaHumanHairSimulator::set_cull_off_screen(bool p_cull) {
	cull_off_screen = p_cull;
}

bool MetaHumanHairSimulator::is_culling_off_screen() const {
	return cull_off_screen;
}

void MetaHumanHairSimulator::set_teleport_distance(float p_distance) {
	teleport_distance = MAX(p_distance, 0.0f);
}

float MetaHumanHairSimulator::get_teleport_distance() const {
	return teleport_distance;
}

void MetaHumanHairSimulator::set_teleport_angle(float p_angle) {
	teleport_angle = MAX(p_angle, 0.0f);
}

float MetaHumanHairSimulator::get_teleport_angle() const {
	return teleport_angle;
}

PackedVector3Array MetaHumanHairSimulator::get_guide_offsets() const {
	PackedVector3Array offsets;
	if (!initialized || simulation.is_null()) {
		return offsets;
	}
	const int point_count = job.point_count;
	const int width = _texture_width(point_count);
	if (uploaded.size() != width * job.guide_count * 8) {
		return offsets;
	}
	offsets.resize(point_count * job.guide_count);
	Vector3 *out = offsets.ptrw();
	const uint16_t *texels = reinterpret_cast<const uint16_t *>(uploaded.ptr());
	for (int i = 0; i < offsets.size(); i++) {
		const uint16_t *texel = texels + ((i / point_count) * width + i % point_count) * 4;
		out[i] = Vector3(Math::half_to_float(texel[0]), Math::half_to_float(texel[1]), Math::half_to_float(texel[2]));
	}
	return offsets;
}

void MetaHumanHairSimulator::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_simulation", "simulation"), &MetaHumanHairSimulator::set_simulation);
	ClassDB::bind_method(D_METHOD("get_simulation"), &MetaHumanHairSimulator::get_simulation);
	ClassDB::bind_method(D_METHOD("set_hair_meshes", "meshes"), &MetaHumanHairSimulator::set_hair_meshes);
	ClassDB::bind_method(D_METHOD("get_hair_meshes"), &MetaHumanHairSimulator::get_hair_meshes);
	ClassDB::bind_method(D_METHOD("set_simulating", "simulating"), &MetaHumanHairSimulator::set_simulating);
	ClassDB::bind_method(D_METHOD("is_simulating"), &MetaHumanHairSimulator::is_simulating);
	ClassDB::bind_method(D_METHOD("set_gravity", "gravity"), &MetaHumanHairSimulator::set_gravity);
	ClassDB::bind_method(D_METHOD("get_gravity"), &MetaHumanHairSimulator::get_gravity);
	ClassDB::bind_method(D_METHOD("set_wind", "wind"), &MetaHumanHairSimulator::set_wind);
	ClassDB::bind_method(D_METHOD("get_wind"), &MetaHumanHairSimulator::get_wind);
	ClassDB::bind_method(D_METHOD("set_damping", "damping"), &MetaHumanHairSimulator::set_damping);
	ClassDB::bind_method(D_METHOD("get_damping"), &MetaHumanHairSimulator::get_damping);
	ClassDB::bind_method(D_METHOD("set_root_stiffness", "stiffness"), &MetaHumanHairSimulator::set_root_stiffness);
	ClassDB::bind_method(D_METHOD("get_root_stiffness"), &MetaHumanHairSimulator::get_root_stiffness);
	ClassDB::bind_method(D_METHOD("set_tip_stiffness", "stiffness"), &MetaHumanHairSimulator::set_tip_stiffness);
	ClassDB::bind_method(D_METHOD("get_tip_stiffness"), &MetaHumanHairSimulator::get_tip_stiffness);
	ClassDB::bind_method(D_METHOD("set_substeps", "substeps"), &MetaHumanHairSimulator::set_substeps);
	ClassDB::bind_method(D_METHOD("get_substeps"), &MetaHumanHairSimulator::get_substeps);
	ClassDB::bind_method(D_METHOD("set_iterations", "iterations"), &MetaHumanHairSimulator::set_iterations);
	ClassDB::bind_method(D_METHOD("get_iterations"), &MetaHumanHairSimulator::get_iterations);
	ClassDB::bind_method(D_METHOD("set_simulation_distance", "distance"), &MetaHumanHairSimulator::set_simulation_distance);
	ClassDB::bind_method(D_METHOD("get_simulation_distance"), &MetaHumanHairSimulator::get_simulation_distance);
	ClassDB::bind_method(D_METHOD("set_lod_distance", "distance"), &MetaHumanHairSimulator::set_lod_distance);
	ClassDB::bind_method(D_METHOD("get_lod_distance"), &MetaHumanHairSimulator::get_lod_distance);
	ClassDB::bind_method(D_METHOD("set_cull_off_screen", "cull"), &MetaHumanHairSimulator::set_cull_off_screen);
	ClassDB::bind_method(D_METHOD("is_culling_off_screen"), &MetaHumanHairSimulator::is_culling_off_screen);
	ClassDB::bind_method(D_METHOD("set_teleport_distance", "distance"), &MetaHumanHairSimulator::set_teleport_distance);
	ClassDB::bind_method(D_METHOD("get_teleport_distance"), &MetaHumanHairSimulator::get_teleport_distance);
	ClassDB::bind_method(D_METHOD("set_teleport_angle", "angle"), &MetaHumanHairSimulator::set_teleport_angle);
	ClassDB::bind_method(D_METHOD("get_teleport_angle"), &MetaHumanHairSimulator::get_teleport_angle);
	ClassDB::bind_method(D_METHOD("teleport"), &MetaHumanHairSimulator::teleport);
	ClassDB::bind_method(D_METHOD("rebind_materials"), &MetaHumanHairSimulator::rebind_materials);
	ClassDB::bind_method(D_METHOD("get_steps_run"), &MetaHumanHairSimulator::get_steps_run);
	ClassDB::bind_method(D_METHOD("get_uploads"), &MetaHumanHairSimulator::get_uploads);
	ClassDB::bind_method(D_METHOD("reset"), &MetaHumanHairSimulator::reset);
	ClassDB::bind_method(D_METHOD("get_max_offset"), &MetaHumanHairSimulator::get_max_offset);
	ClassDB::bind_method(D_METHOD("get_mean_offset"), &MetaHumanHairSimulator::get_mean_offset);
	ClassDB::bind_method(D_METHOD("get_guide_offsets"), &MetaHumanHairSimulator::get_guide_offsets);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "simulation", PROPERTY_HINT_RESOURCE_TYPE, MetaHumanHairSimulation::get_class_static()), "set_simulation", "get_simulation");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "hair_meshes", PROPERTY_HINT_ARRAY_TYPE, "NodePath"), "set_hair_meshes", "get_hair_meshes");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "simulating"), "set_simulating", "is_simulating");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "gravity", PROPERTY_HINT_NONE, "suffix:m/s²"), "set_gravity", "get_gravity");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "wind", PROPERTY_HINT_NONE, "suffix:m/s²"), "set_wind", "get_wind");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "damping", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_damping", "get_damping");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "root_stiffness", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_root_stiffness", "get_root_stiffness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tip_stiffness", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_tip_stiffness", "get_tip_stiffness");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "substeps", PROPERTY_HINT_RANGE, "1,16,1"), "set_substeps", "get_substeps");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "iterations", PROPERTY_HINT_RANGE, "1,16,1"), "set_iterations", "get_iterations");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "simulation_distance", PROPERTY_HINT_RANGE, "0,50,0.1,or_greater,suffix:m"), "set_simulation_distance", "get_simulation_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lod_distance", PROPERTY_HINT_RANGE, "0,20,0.1,or_greater,suffix:m"), "set_lod_distance", "get_lod_distance");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cull_off_screen"), "set_cull_off_screen", "is_culling_off_screen");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "teleport_distance", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:m"), "set_teleport_distance", "get_teleport_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "teleport_angle", PROPERTY_HINT_RANGE, "0,180,0.1,radians_as_degrees"), "set_teleport_angle", "get_teleport_angle");
}
