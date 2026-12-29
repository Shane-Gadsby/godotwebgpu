/**************************************************************************/
/*  test_animation.cpp                                                    */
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

TEST_FORCE_LINK(test_animation)

#include "core/math/random_pcg.h"
#include "scene/resources/animation.h"

namespace TestAnimation {

TEST_CASE("[Animation] Empty animation getters") {
	const Ref<Animation> animation = memnew(Animation);

	CHECK(animation->get_length() == doctest::Approx(real_t(1.0)));
	CHECK(animation->get_step() == doctest::Approx(real_t(1.0 / 30)));
}

TEST_CASE("[Animation] Create value track") {
	// This creates an animation that makes the node "Enemy" move to the right by
	// 100 pixels in 0.5 seconds.
	Ref<Animation> animation = memnew(Animation);
	const int track_index = animation->add_track(Animation::TYPE_VALUE);
	CHECK(track_index == 0);
	animation->track_set_path(track_index, NodePath("Enemy:position:x"));
	animation->track_insert_key(track_index, 0.0, 0);
	animation->track_insert_key(track_index, 0.5, 100);

	CHECK(animation->get_track_count() == 1);
	CHECK(!animation->track_is_compressed(0));
	CHECK(int(animation->track_get_key_value(0, 0)) == 0);
	CHECK(int(animation->track_get_key_value(0, 1)) == 100);

	CHECK(animation->value_track_interpolate(0, -0.2) == doctest::Approx(0.0));
	CHECK(animation->value_track_interpolate(0, 0.0) == doctest::Approx(0.0));
	CHECK(animation->value_track_interpolate(0, 0.2) == doctest::Approx(40.0));
	CHECK(animation->value_track_interpolate(0, 0.4) == doctest::Approx(80.0));
	CHECK(animation->value_track_interpolate(0, 0.5) == doctest::Approx(100.0));
	CHECK(animation->value_track_interpolate(0, 0.6) == doctest::Approx(100.0));

	CHECK(animation->track_get_key_transition(0, 0) == doctest::Approx(real_t(1.0)));
	CHECK(animation->track_get_key_transition(0, 1) == doctest::Approx(real_t(1.0)));

	ERR_PRINT_OFF;
	// Nonexistent keys.
	CHECK(animation->track_get_key_value(0, 2).is_null());
	CHECK(animation->track_get_key_value(0, -1).is_null());
	CHECK(animation->track_get_key_transition(0, 2) == doctest::Approx(real_t(-1.0)));
	// Nonexistent track (and keys).
	CHECK(animation->track_get_key_value(1, 0).is_null());
	CHECK(animation->track_get_key_value(1, 1).is_null());
	CHECK(animation->track_get_key_value(1, 2).is_null());
	CHECK(animation->track_get_key_value(1, -1).is_null());
	CHECK(animation->track_get_key_transition(1, 0) == doctest::Approx(real_t(-1.0)));

	// This is a value track, so the methods below should return errors.
	CHECK(animation->try_position_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->try_rotation_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->try_scale_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->bezier_track_interpolate(0, 0.0) == doctest::Approx(0.0));
	CHECK(animation->try_blend_shape_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
}

TEST_CASE("[Animation] Create 3D position track") {
	Ref<Animation> animation = memnew(Animation);
	const int track_index = animation->add_track(Animation::TYPE_POSITION_3D);
	animation->track_set_path(track_index, NodePath("Enemy:position"));
	animation->position_track_insert_key(track_index, 0.0, Vector3(0, 1, 2));
	animation->position_track_insert_key(track_index, 0.5, Vector3(3.5, 4, 5));

	CHECK(animation->get_track_count() == 1);
	CHECK(!animation->track_is_compressed(0));
	CHECK(Vector3(animation->track_get_key_value(0, 0)).is_equal_approx(Vector3(0, 1, 2)));
	CHECK(Vector3(animation->track_get_key_value(0, 1)).is_equal_approx(Vector3(3.5, 4, 5)));

	Vector3 r_interpolation;

	CHECK(animation->try_position_track_interpolate(0, -0.2, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Vector3(0, 1, 2)));

	CHECK(animation->try_position_track_interpolate(0, 0.0, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Vector3(0, 1, 2)));

	CHECK(animation->try_position_track_interpolate(0, 0.2, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Vector3(1.4, 2.2, 3.2)));

	CHECK(animation->try_position_track_interpolate(0, 0.4, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Vector3(2.8, 3.4, 4.4)));

	CHECK(animation->try_position_track_interpolate(0, 0.5, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Vector3(3.5, 4, 5)));

	CHECK(animation->try_position_track_interpolate(0, 0.6, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Vector3(3.5, 4, 5)));

	// 3D position tracks always use linear interpolation for performance reasons.
	CHECK(animation->track_get_key_transition(0, 0) == doctest::Approx(real_t(1.0)));
	CHECK(animation->track_get_key_transition(0, 1) == doctest::Approx(real_t(1.0)));

	// This is a 3D position track, so the methods below should return errors.
	ERR_PRINT_OFF;
	CHECK(animation->value_track_interpolate(0, 0.0).is_null());
	CHECK(animation->try_rotation_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->try_scale_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->bezier_track_interpolate(0, 0.0) == doctest::Approx(0.0));
	CHECK(animation->try_blend_shape_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
}

TEST_CASE("[Animation] Create 3D rotation track") {
	Ref<Animation> animation = memnew(Animation);
	const int track_index = animation->add_track(Animation::TYPE_ROTATION_3D);
	animation->track_set_path(track_index, NodePath("Enemy:rotation"));
	animation->rotation_track_insert_key(track_index, 0.0, Quaternion::from_euler(Vector3(0, 1, 2)));
	animation->rotation_track_insert_key(track_index, 0.5, Quaternion::from_euler(Vector3(3.5, 4, 5)));

	CHECK(animation->get_track_count() == 1);
	CHECK(!animation->track_is_compressed(0));
	CHECK(Quaternion(animation->track_get_key_value(0, 0)).is_equal_approx(Quaternion::from_euler(Vector3(0, 1, 2))));
	CHECK(Quaternion(animation->track_get_key_value(0, 1)).is_equal_approx(Quaternion::from_euler(Vector3(3.5, 4, 5))));

	Quaternion r_interpolation;

	CHECK(animation->try_rotation_track_interpolate(0, -0.2, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Quaternion(0.403423, 0.259035, 0.73846, 0.47416)));

	CHECK(animation->try_rotation_track_interpolate(0, 0.0, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Quaternion(0.403423, 0.259035, 0.73846, 0.47416)));

	CHECK(animation->try_rotation_track_interpolate(0, 0.2, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Quaternion(0.336182, 0.30704, 0.751515, 0.477425)));

	CHECK(animation->try_rotation_track_interpolate(0, 0.4, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Quaternion(0.266585, 0.352893, 0.759303, 0.477344)));

	CHECK(animation->try_rotation_track_interpolate(0, 0.5, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Quaternion(0.231055, 0.374912, 0.761204, 0.476048)));

	CHECK(animation->try_rotation_track_interpolate(0, 0.6, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Quaternion(0.231055, 0.374912, 0.761204, 0.476048)));

	// 3D rotation tracks always use linear interpolation for performance reasons.
	CHECK(animation->track_get_key_transition(0, 0) == doctest::Approx(real_t(1.0)));
	CHECK(animation->track_get_key_transition(0, 1) == doctest::Approx(real_t(1.0)));

	// This is a 3D rotation track, so the methods below should return errors.
	ERR_PRINT_OFF;
	CHECK(animation->value_track_interpolate(0, 0.0).is_null());
	CHECK(animation->try_position_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->try_scale_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->bezier_track_interpolate(0, 0.0) == doctest::Approx(real_t(0.0)));
	CHECK(animation->try_blend_shape_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
}

TEST_CASE("[Animation] Create 3D scale track") {
	Ref<Animation> animation = memnew(Animation);
	const int track_index = animation->add_track(Animation::TYPE_SCALE_3D);
	animation->track_set_path(track_index, NodePath("Enemy:scale"));
	animation->scale_track_insert_key(track_index, 0.0, Vector3(0, 1, 2));
	animation->scale_track_insert_key(track_index, 0.5, Vector3(3.5, 4, 5));

	CHECK(animation->get_track_count() == 1);
	CHECK(!animation->track_is_compressed(0));
	CHECK(Vector3(animation->track_get_key_value(0, 0)).is_equal_approx(Vector3(0, 1, 2)));
	CHECK(Vector3(animation->track_get_key_value(0, 1)).is_equal_approx(Vector3(3.5, 4, 5)));

	Vector3 r_interpolation;

	CHECK(animation->try_scale_track_interpolate(0, -0.2, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Vector3(0, 1, 2)));

	CHECK(animation->try_scale_track_interpolate(0, 0.0, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Vector3(0, 1, 2)));

	CHECK(animation->try_scale_track_interpolate(0, 0.2, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Vector3(1.4, 2.2, 3.2)));

	CHECK(animation->try_scale_track_interpolate(0, 0.4, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Vector3(2.8, 3.4, 4.4)));

	CHECK(animation->try_scale_track_interpolate(0, 0.5, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Vector3(3.5, 4, 5)));

	CHECK(animation->try_scale_track_interpolate(0, 0.6, &r_interpolation) == OK);
	CHECK(r_interpolation.is_equal_approx(Vector3(3.5, 4, 5)));

	// 3D scale tracks always use linear interpolation for performance reasons.
	CHECK(animation->track_get_key_transition(0, 0) == doctest::Approx(1.0));
	CHECK(animation->track_get_key_transition(0, 1) == doctest::Approx(1.0));

	// This is a 3D scale track, so the methods below should return errors.
	ERR_PRINT_OFF;
	CHECK(animation->value_track_interpolate(0, 0.0).is_null());
	CHECK(animation->try_position_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->try_rotation_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->bezier_track_interpolate(0, 0.0) == doctest::Approx(0.0));
	CHECK(animation->try_blend_shape_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
}

TEST_CASE("[Animation] Create blend shape track") {
	Ref<Animation> animation = memnew(Animation);
	const int track_index = animation->add_track(Animation::TYPE_BLEND_SHAPE);
	animation->track_set_path(track_index, NodePath("Enemy:scale"));
	// Negative values for blend shapes should work as expected.
	animation->blend_shape_track_insert_key(track_index, 0.0, -1.0);
	animation->blend_shape_track_insert_key(track_index, 0.5, 1.0);

	CHECK(animation->get_track_count() == 1);
	CHECK(!animation->track_is_compressed(0));

	float r_blend = 0.0f;

	CHECK(animation->blend_shape_track_get_key(0, 0, &r_blend) == OK);
	CHECK(r_blend == doctest::Approx(-1.0f));

	CHECK(animation->blend_shape_track_get_key(0, 1, &r_blend) == OK);
	CHECK(r_blend == doctest::Approx(1.0f));

	CHECK(animation->try_blend_shape_track_interpolate(0, -0.2, &r_blend) == OK);
	CHECK(r_blend == doctest::Approx(-1.0f));

	CHECK(animation->try_blend_shape_track_interpolate(0, 0.0, &r_blend) == OK);
	CHECK(r_blend == doctest::Approx(-1.0f));

	CHECK(animation->try_blend_shape_track_interpolate(0, 0.2, &r_blend) == OK);
	CHECK(r_blend == doctest::Approx(-0.2f));

	CHECK(animation->try_blend_shape_track_interpolate(0, 0.4, &r_blend) == OK);
	CHECK(r_blend == doctest::Approx(0.6f));

	CHECK(animation->try_blend_shape_track_interpolate(0, 0.5, &r_blend) == OK);
	CHECK(r_blend == doctest::Approx(1.0f));

	CHECK(animation->try_blend_shape_track_interpolate(0, 0.6, &r_blend) == OK);
	CHECK(r_blend == doctest::Approx(1.0f));

	// Blend shape tracks always use linear interpolation for performance reasons.
	CHECK(animation->track_get_key_transition(0, 0) == doctest::Approx(real_t(1.0)));
	CHECK(animation->track_get_key_transition(0, 1) == doctest::Approx(real_t(1.0)));

	// This is a blend shape track, so the methods below should return errors.
	ERR_PRINT_OFF;
	CHECK(animation->value_track_interpolate(0, 0.0).is_null());
	CHECK(animation->try_position_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->try_rotation_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->try_scale_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->bezier_track_interpolate(0, 0.0) == doctest::Approx(0.0));
	ERR_PRINT_ON;
}

TEST_CASE("[Animation] Create Bezier track") {
	Ref<Animation> animation = memnew(Animation);
	const int track_index = animation->add_track(Animation::TYPE_BEZIER);
	animation->track_set_path(track_index, NodePath("Enemy:scale"));
	animation->bezier_track_insert_key(track_index, 0.0, -1.0, Vector2(-1, -1), Vector2(1, 1));
	animation->bezier_track_insert_key(track_index, 0.5, 1.0, Vector2(0, 1), Vector2(1, 0.5));

	CHECK(animation->get_track_count() == 1);
	CHECK(!animation->track_is_compressed(0));

	CHECK(animation->bezier_track_get_key_value(0, 0) == doctest::Approx(real_t(-1.0)));
	CHECK(animation->bezier_track_get_key_value(0, 1) == doctest::Approx(real_t(1.0)));

	CHECK(animation->bezier_track_interpolate(0, -0.2) == doctest::Approx(real_t(-1.0)));
	CHECK(animation->bezier_track_interpolate(0, 0.0) == doctest::Approx(real_t(-1.0)));
	CHECK(animation->bezier_track_interpolate(0, 0.2) == doctest::Approx(real_t(-0.76057207584381)));
	CHECK(animation->bezier_track_interpolate(0, 0.4) == doctest::Approx(real_t(-0.39975279569626)));
	CHECK(animation->bezier_track_interpolate(0, 0.5) == doctest::Approx(real_t(1.0)));
	CHECK(animation->bezier_track_interpolate(0, 0.6) == doctest::Approx(real_t(1.0)));

	// This is a bezier track, so the methods below should return errors.
	ERR_PRINT_OFF;
	CHECK(animation->value_track_interpolate(0, 0.0).is_null());
	CHECK(animation->try_position_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->try_rotation_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->try_scale_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	CHECK(animation->try_blend_shape_track_interpolate(0, 0.0, nullptr) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
}

// Noisy captured-style motion at 60 keys a second, one track for each entry of p_types.
static Ref<Animation> make_captured_clip(const LocalVector<Animation::TrackType> &p_types, int p_key_count, double p_noise = 0.01, double p_speed_step = 0.37) {
	const double key_step = 1.0 / 60.0;
	Ref<Animation> animation = memnew(Animation);
	animation->set_length((p_key_count - 1) * key_step);
	RandomPCG rng(1186);
	for (int i = 0; i < (int)p_types.size(); i++) {
		animation->add_track(p_types[i]);
		animation->track_set_path(i, NodePath("Node" + itos(i)));
		const double speed = 1.0 + p_speed_step * i;
		for (int k = 0; k < p_key_count; k++) {
			const double time = k * key_step;
			const double value = Math::sin(time * speed) + rng.randf() * p_noise * (i % 7 + 1);
			switch (p_types[i]) {
				case Animation::TYPE_ROTATION_3D: {
					animation->rotation_track_insert_key(i, time, Quaternion(Vector3(1, 2, 3).normalized(), value));
				} break;
				case Animation::TYPE_POSITION_3D: {
					animation->position_track_insert_key(i, time, Vector3(value, value * 0.5, -value));
				} break;
				case Animation::TYPE_SCALE_3D: {
					animation->scale_track_insert_key(i, time, Vector3(value, value * 0.5, -value) + Vector3(3, 3, 3));
				} break;
				default: {
					animation->blend_shape_track_insert_key(i, time, value);
				} break;
			}
		}
	}
	return animation;
}

// Compares every track at every key time of make_captured_clip().
static void check_compressed_close(const Ref<Animation> &p_source, const Ref<Animation> &p_compressed, int p_key_count, double p_tolerance) {
	double rotation_error = 0.0;
	double position_error = 0.0;
	double scale_error = 0.0;
	double blend_error = 0.0;
	for (int i = 0; i < p_source->get_track_count(); i++) {
		REQUIRE(p_compressed->track_is_compressed(i));
		for (int k = 0; k < p_key_count; k++) {
			const double time = k / 60.0;
			switch (p_source->track_get_type(i)) {
				case Animation::TYPE_ROTATION_3D: {
					Quaternion expected, got;
					p_source->try_rotation_track_interpolate(i, time, &expected);
					p_compressed->try_rotation_track_interpolate(i, time, &got);
					rotation_error = MAX(rotation_error, (double)expected.angle_to(got));
				} break;
				case Animation::TYPE_POSITION_3D: {
					Vector3 expected, got;
					p_source->try_position_track_interpolate(i, time, &expected);
					p_compressed->try_position_track_interpolate(i, time, &got);
					position_error = MAX(position_error, (double)expected.distance_to(got));
				} break;
				case Animation::TYPE_SCALE_3D: {
					Vector3 expected, got;
					p_source->try_scale_track_interpolate(i, time, &expected);
					p_compressed->try_scale_track_interpolate(i, time, &got);
					scale_error = MAX(scale_error, (double)expected.distance_to(got));
				} break;
				default: {
					float expected = 0.0;
					float got = 0.0;
					p_source->try_blend_shape_track_interpolate(i, time, &expected);
					p_compressed->try_blend_shape_track_interpolate(i, time, &got);
					blend_error = MAX(blend_error, (double)Math::abs(expected - got));
				} break;
			}
		}
	}
	CHECK(rotation_error < p_tolerance);
	CHECK(position_error < p_tolerance);
	CHECK(scale_error < p_tolerance);
	CHECK(blend_error < p_tolerance);
}

TEST_CASE("[Animation] Compressing into several pages keeps every track close to its keys") {
	// Enough tracks and keys that pages fill up with time keys at every possible size, which is what a
	// rolled back page end depends on.
	const int key_count = 480;
	LocalVector<Animation::TrackType> types;
	for (int i = 0; i < 8; i++) {
		types.push_back(Animation::TYPE_ROTATION_3D);
		types.push_back(Animation::TYPE_POSITION_3D);
		types.push_back(Animation::TYPE_SCALE_3D);
		types.push_back(Animation::TYPE_BLEND_SHAPE);
	}
	const Ref<Animation> source = make_captured_clip(types, key_count);

	for (const uint32_t fps : { 60, 120 }) {
		for (const uint32_t page_size : { 4096, 8192 }) {
			Ref<Animation> compressed = source->duplicate();
			compressed->compress(page_size, fps);
			CAPTURE(fps);
			CAPTURE(page_size);
			// The 16 bit quantisation allows about 0.002 here.
			check_compressed_close(source, compressed, key_count, 0.005);
		}
	}
}

TEST_CASE("[Animation] Compressing more tracks than the page size holds raises the page size") {
	const int key_count = 30;
	LocalVector<Animation::TrackType> types;

	SUBCASE("250 position tracks, default arguments") {
		for (int i = 0; i < 250; i++) {
			types.push_back(Animation::TYPE_POSITION_3D);
		}
		const Ref<Animation> source = make_captured_clip(types, key_count, 0.01, 0.01);
		Ref<Animation> compressed = source->duplicate();
		compressed->compress();
		check_compressed_close(source, compressed, key_count, 0.005);
	}

	SUBCASE("80 bones with position, rotation and scale tracks, default arguments") {
		for (int i = 0; i < 80; i++) {
			types.push_back(Animation::TYPE_POSITION_3D);
			types.push_back(Animation::TYPE_ROTATION_3D);
			types.push_back(Animation::TYPE_SCALE_3D);
		}
		const Ref<Animation> source = make_captured_clip(types, key_count, 0.01, 0.01);
		Ref<Animation> compressed = source->duplicate();
		compressed->compress();
		check_compressed_close(source, compressed, key_count, 0.005);
	}

	SUBCASE("Several keys a frame, so that one frame outgrows a page that holds one key a track") {
		for (int i = 0; i < 113; i++) {
			types.push_back(Animation::TYPE_ROTATION_3D);
		}
		const Ref<Animation> source = make_captured_clip(types, key_count, 0.0, 0.01);
		Ref<Animation> compressed = source->duplicate();
		compressed->compress(4096, 30);
		// Half the frame rate of the keys, so some move by up to half a frame.
		check_compressed_close(source, compressed, key_count, 0.05);
	}
}

TEST_CASE("[Animation] Compressing keys further apart than a page can address") {
	Ref<Animation> animation = memnew(Animation);
	animation->set_length(2000.0);
	animation->add_track(Animation::TYPE_POSITION_3D);
	animation->position_track_insert_key(0, 600.0, Vector3(0, 0, 0));
	animation->position_track_insert_key(0, 2000.0, Vector3(14, 28, -14));
	animation->compress();
	REQUIRE(animation->track_is_compressed(0));

	for (const double time : { 0.0, 600.0, 1300.0, 2000.0 }) {
		Vector3 position;
		animation->try_position_track_interpolate(0, time, &position);
		CAPTURE(time);
		CHECK(position.distance_to(Vector3(1, 2, -1) * (MAX(time - 600.0, 0.0) / 100.0)) < 0.01);
	}
}

TEST_CASE("[Animation] Compression that can't be done leaves the animation as it was") {
	Ref<Animation> animation = memnew(Animation);
	animation->add_track(Animation::TYPE_POSITION_3D);
	uint32_t fps = 120;

	SUBCASE("More keys of one track within a frame than a page can address") {
		RandomPCG rng(1187);
		for (int k = 0; k < 6000; k++) {
			animation->position_track_insert_key(0, k * 0.00005, Vector3(rng.randf(), rng.randf(), rng.randf()));
		}
		fps = 1;
	}
	SUBCASE("A key before frame 0") {
		animation->position_track_insert_key(0, -0.5, Vector3(0, 0, 0));
		animation->position_track_insert_key(0, 0.5, Vector3(1, 1, 1));
	}
	SUBCASE("0 frames a second") {
		animation->position_track_insert_key(0, 0.0, Vector3(1, 1, 1));
		fps = 0;
	}

	const int key_count = animation->track_get_key_count(0);
	ERR_PRINT_OFF;
	animation->compress(8192, fps);
	ERR_PRINT_ON;
	CHECK_FALSE(animation->track_is_compressed(0));
	CHECK(animation->track_get_key_count(0) == key_count);
	CHECK(animation->track_get_interpolation_type(0) == Animation::INTERPOLATION_LINEAR);
}

} // namespace TestAnimation
