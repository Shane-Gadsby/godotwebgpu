/**************************************************************************/
/*  test_metahuman_hair_solver.h                                          */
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

#include "../metahuman_hair_simulator.h"

#include "core/math/random_pcg.h"
#include "tests/test_macros.h"

namespace TestMetaHumanHairSolver {

// The solver one guide, one point and one collider at a time, with nothing skipped: what the fast
// one has to agree with.
struct PlainSolver {
	LocalVector<Vector3> positions;
	LocalVector<Vector3> previous;

	static Vector3 closest(const Vector3 &p_point, const Vector3 &p_a, const Vector3 &p_b) {
		const Vector3 axis = p_b - p_a;
		const float length_squared = axis.length_squared();
		if (length_squared < 1e-10f) {
			return p_a;
		}
		return p_a + axis * CLAMP((float)(p_point - p_a).dot(axis) / length_squared, 0.0f, 1.0f);
	}

	void step(const MetaHumanHairSimulator::Job &j) {
		const float dt = j.settings.get_step();
		const int point_count = j.point_count;
		const float keep = 1.0f - j.settings.damping;
		for (uint32_t i = 0; i < positions.size(); i++) {
			if (i % point_count == 0) {
				positions[i] = j.targets[i];
				previous[i] = j.targets[i];
				continue;
			}
			const Vector3 velocity = (positions[i] - previous[i]) * keep;
			previous[i] = positions[i];
			positions[i] += velocity + j.accelerations[i / point_count] * dt * dt;
		}
		for (int it = 0; it < j.settings.iterations; it++) {
			for (int g = 0; g < j.guide_count; g++) {
				const int base = g * point_count;
				for (int p = 1; p < point_count; p++) {
					Vector3 &a = positions[base + p - 1];
					Vector3 &b = positions[base + p];
					const Vector3 d = b - a;
					const float length = d.length();
					if (length > 1e-7f) {
						const Vector3 correction = d * ((length - j.segment_lengths[base + p]) / length);
						if (p == 1) {
							b -= correction;
						} else {
							a += correction * 0.5f;
							b -= correction * 0.5f;
						}
					}
					const float t = float(p) / (point_count - 1);
					const float stiffness = Math::lerp(j.settings.root_stiffness, j.settings.tip_stiffness, Math::sqrt(t));
					b += (j.targets[base + p] - b) * (stiffness / j.settings.iterations);
					if (t < 0.2f) {
						continue;
					}
					for (const MetaHumanHairCapsule &collider : j.colliders) {
						const Vector3 center = closest(b, collider.a, collider.b);
						const Vector3 offset = b - center;
						const float distance_squared = offset.length_squared();
						float radius = collider.radius + j.margin;
						if (distance_squared >= radius * radius || distance_squared <= 1e-12f) {
							continue;
						}
						const Vector3 rest = j.rest[base + p];
						radius = MIN(radius, (float)rest.distance_to(closest(rest, collider.rest_a, collider.rest_b)));
						if (distance_squared < radius * radius) {
							b = center + offset * (radius / Math::sqrt(distance_squared));
						}
					}
				}
			}
		}
	}
};

// A head 1.6 m up with p_guides hanging from it in every direction, a skull, a neck and shoulders.
inline void make_job(MetaHumanHairSimulator::Job &j, int p_guides, int p_points) {
	RandomPCG random(1198);
	j.point_count = p_points;
	j.guide_count = p_guides;
	j.rest.resize(p_guides * p_points);
	Vector3 *rest = j.rest.ptrw();
	for (int g = 0; g < p_guides; g++) {
		const float around = random.random(0.0f, (float)Math::TAU);
		const float up = random.random(0.1f, 1.4f);
		const Vector3 out(Math::cos(around) * Math::cos(up), Math::sin(up), Math::sin(around) * Math::cos(up));
		const float segment = random.random(0.006f, 0.022f);
		Vector3 at = Vector3(0, 1.66, 0) + out * 0.1f;
		for (int p = 0; p < p_points; p++) {
			rest[g * p_points + p] = at;
			const float fall = float(p) / p_points;
			at += (out * (1.0f - fall) + Vector3(0, -1.5, 0) * fall).normalized() * segment;
		}
		for (int k = 0; k < 4; k++) {
			j.root_bones.push_back(0);
			j.root_weights.push_back(k == 0 ? 1.0f : 0.0f);
		}
	}
	const Vector3 ends[5][2] = {
		{ Vector3(0, 1.66, 0), Vector3(0, 1.66, 0) },
		{ Vector3(0, 1.6, 0), Vector3(0, 1.45, 0) },
		{ Vector3(-0.2, 1.42, 0), Vector3(0.2, 1.42, 0) },
		{ Vector3(0, 1.4, -0.05), Vector3(0, 1.2, -0.05) },
		{ Vector3(0, 1.3, 0.3), Vector3(0, 1.3, 0.3) },
	};
	const float radii[5] = { 0.1f, 0.06f, 0.07f, 0.12f, 0.05f };
	for (int c = 0; c < 5; c++) {
		MetaHumanHairCapsule capsule;
		capsule.a = capsule.rest_a = ends[c][0];
		capsule.b = capsule.rest_b = ends[c][1];
		capsule.radius = radii[c];
		j.colliders.push_back(capsule);
	}
	j.margin = 0.003f;
	j.steps = 2;
	j.skin.push_back(Transform3D());
	MetaHumanHairSimulator::prepare_job(j);
}

// The head of one frame: an idle, a fast shake and a deep nod, seven seconds in all.
inline Transform3D head_pose(int p_frame) {
	const float t = p_frame / 60.0f;
	float yaw = 0.1f * Math::sin(t * 1.7f);
	float pitch = 0.05f * Math::sin(t * 2.3f);
	if (t > 2.0f && t < 4.0f) {
		yaw += 0.9f * Math::sin(t * 7.0f);
	} else if (t > 4.0f && t < 6.0f) {
		pitch += 0.8f * Math::sin(t * 3.0f);
	}
	const Vector3 pivot(0, 1.55, 0);
	const Basis basis = Basis(Vector3(0, 1, 0), yaw) * Basis(Vector3(1, 0, 0), pitch);
	return Transform3D(basis, pivot - basis.xform(pivot));
}

TEST_CASE("[MetaHuman] Hair solver: four guides at a time give the plain solver's shape") {
	// 61 guides: the last block is not full. 16 points as imported, and a count that is not.
	for (const int points : { 16, 9 }) {
		MetaHumanHairSimulator::Job job;
		make_job(job, 61, points);
		PlainSolver plain;
		float worst = 0.0;
		int pushed = 0;
		for (int frame = 0; frame < 420; frame++) {
			const Transform3D head = head_pose(frame);
			job.skin[0] = head;
			job.colliders[0].a = job.colliders[0].b = head.xform(job.colliders[0].rest_a);
			MetaHumanHairSimulator::run_job(&job);
			if (frame == 0) {
				for (uint32_t i = 0; i < job.positions.size(); i++) {
					plain.positions.push_back(job.targets[i]);
					plain.previous.push_back(job.targets[i]);
				}
			}
			for (int s = 0; s < job.steps; s++) {
				plain.step(job);
			}
			for (uint32_t i = 0; i < job.positions.size(); i++) {
				worst = MAX(worst, (float)job.positions[i].distance_to(plain.positions[i]));
				for (const MetaHumanHairCapsule &collider : job.colliders) {
					const Vector3 center = PlainSolver::closest(job.positions[i], collider.a, collider.b);
					pushed += job.positions[i].distance_to(center) < collider.radius + job.margin + 1e-4f;
				}
			}
		}
		INFO("points ", points, " worst ", worst, " touching ", pushed);
		// The colliders took part, so that skipping one by mistake would show.
		CHECK(pushed > 1000);
		CHECK(worst < 1e-5f);
	}
}

// The offsets as the meshes get them, one per guide point, in skeleton space.
inline LocalVector<Vector3> drawn(const MetaHumanHairSimulator::Job &j) {
	const int width = ((j.point_count + 31) / 32) * 32;
	const uint16_t *texels = reinterpret_cast<const uint16_t *>(j.offsets.ptr());
	LocalVector<Vector3> offsets;
	for (int g = 0; g < j.guide_count; g++) {
		for (int p = 0; p < j.point_count; p++) {
			const uint16_t *texel = texels + (g * width + p) * 4;
			offsets.push_back(Vector3(Math::half_to_float(texel[0]), Math::half_to_float(texel[1]), Math::half_to_float(texel[2])));
		}
	}
	return offsets;
}

// The far level of detail as MetaHumanHairSimulator sets it up: one step of 1/60 s for two of 1/120 s.
inline void reduce(MetaHumanHairSimulator::Job &j, bool p_compensated) {
	j.settings.substeps = 1;
	j.steps = 1;
	j.step_ratio = p_compensated ? 2.0f : 1.0f;
}

// The mean distance between the guide points of two runs of the same motion, full detail and reduced.
inline float reduced_error(bool p_compensated) {
	MetaHumanHairSimulator::Job full;
	MetaHumanHairSimulator::Job far_off;
	make_job(full, 61, 16);
	make_job(far_off, 61, 16);
	reduce(far_off, p_compensated);
	double error = 0.0;
	for (int frame = 0; frame < 420; frame++) {
		full.skin[0] = far_off.skin[0] = head_pose(frame);
		MetaHumanHairSimulator::run_job(&full);
		MetaHumanHairSimulator::run_job(&far_off);
		for (uint32_t i = 0; i < full.positions.size(); i++) {
			error += full.positions[i].distance_to(far_off.positions[i]);
		}
	}
	return error / (420 * full.positions.size());
}

TEST_CASE("[MetaHuman] Hair solver: half the steps swing much as all of them do") {
	const float compensated = reduced_error(true);
	const float plain = reduced_error(false);
	INFO("compensated ", compensated, " m, not compensated ", plain, " m");
	CHECK(compensated < 0.006f);
	CHECK(compensated < plain * 0.5f);
}

// The largest change of any drawn offset from one frame to the next while the level changes, on a
// head held tilted with its hair at rest, so that nothing but the level can move it.
inline float level_change_jump(float p_blend_per_frame) {
	MetaHumanHairSimulator::Job job;
	make_job(job, 61, 16);
	job.skin[0] = head_pose(0);
	job.skin[0].basis = Basis(Vector3(0, 0, 1), 0.7) * job.skin[0].basis;
	for (int frame = 0; frame < 400; frame++) {
		MetaHumanHairSimulator::run_job(&job);
	}
	LocalVector<Vector3> before = drawn(job);
	float jump = 0.0;
	float follow = 0.0;
	// Out to the far level and back.
	for (int frame = 0; frame < 240; frame++) {
		follow = Math::move_toward(follow, frame < 120 ? 1.0f : 0.0f, p_blend_per_frame);
		if (frame == 0) {
			reduce(job, true);
		} else if (frame == 120) {
			job.settings.substeps = 2;
			job.steps = 2;
			job.step_ratio = 1.0;
		}
		job.follow = follow;
		MetaHumanHairSimulator::run_job(&job);
		const LocalVector<Vector3> now = drawn(job);
		for (uint32_t i = 0; i < now.size(); i++) {
			jump = MAX(jump, (float)now[i].distance_to(before[i]));
		}
		before = now;
		if (frame == 119) {
			// At the far level the followers are drawn as their leaders are.
			int own = 0;
			for (const int g : job.followers) {
				own += !now[g * 16 + 15].is_equal_approx(now[job.leader_of[g] * 16 + 15]);
			}
			CHECK(job.leaders.size() == 16);
			CHECK(own == 0);
		}
	}
	return jump;
}

TEST_CASE("[MetaHuman] Hair solver: a change of level of detail does not pop") {
	// Half a second, as the simulator blends, against all at once.
	const float blended = level_change_jump(1.0f / 30.0f);
	const float at_once = level_change_jump(1.0f);
	INFO("blended ", blended, " m a frame, at once ", at_once, " m");
	CHECK(at_once > 0.004f);
	CHECK(blended < at_once * 0.25f);
}

} // namespace TestMetaHumanHairSolver
