/**************************************************************************/
/*  camera_knocks.cpp                                                     */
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

#include "camera_knocks.h"

#include "core/math/math_funcs.h"
#include "servers/display/display_server.h"

void CameraKnocks::set_player_scale(real_t p_scale, bool p_chosen) {
	player_scale = CLAMP(p_scale, (real_t)0, (real_t)1);
	player_chose = p_chosen;
}

real_t CameraKnocks::get_player_scale() {
	if (!player_chose) {
		const DisplayServer *ds = DisplayServer::get_singleton();
		if (ds && ds->accessibility_should_reduce_animation() > 0) {
			return 0;
		}
	}
	return player_scale;
}

void CameraKnocks::add(real_t p_strength, double p_duration) {
	ERR_FAIL_COND_MSG(!(p_strength >= 0) || !(p_duration > 0), "A shake needs a strength and a duration above 0.");
	if (knocks.size() >= 32) {
		knocks.remove_at(0); // The oldest has nearly died away.
	}
	if (knocks.is_empty()) {
		time = Math::randf() * 100; // Not the same shake every time.
	}
	knocks.push_back({ p_strength, p_duration, 0 });
}

void CameraKnocks::stop() {
	knocks.clear();
	value = Vector3();
}

Vector3 CameraKnocks::step(double p_delta) {
	time += p_delta;
	real_t sum = 0, strongest = 0;
	for (uint32_t i = 0; i < knocks.size();) {
		Knock &k = knocks[i];
		k.elapsed += p_delta;
		if (k.elapsed >= k.duration) {
			knocks.remove_at(i);
			continue;
		}
		const real_t left = 1 - k.elapsed / k.duration;
		const real_t now = k.strength * left * left;
		sum += now;
		strongest = MAX(strongest, now);
		i++;
	}
	const real_t strength = MIN(sum, strongest * 2) * get_player_scale();
	value = Vector3();
	if (strength > 0) {
		for (int axis = 0; axis < 3; axis++) {
			// Three waves that do not line up look random, and stay smooth at any frame rate.
			const double p = time * Math::TAU + axis * 17.3;
			value[axis] = strength * (0.5 * Math::sin(p * 9.1 + axis) + 0.3 * Math::sin(p * 14.7 + axis * 2.1) + 0.2 * Math::sin(p * 23.3 + axis * 4.7));
		}
	}
	return value;
}
