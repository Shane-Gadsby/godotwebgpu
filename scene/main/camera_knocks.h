/**************************************************************************/
/*  camera_knocks.h                                                       */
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

// The knocks of one camera, Camera2D or Camera3D: each a noise that dies away. Several add up, to at most twice the strongest.
class CameraKnocks {
	struct Knock {
		real_t strength = 0;
		double duration = 0;
		double elapsed = 0;
	};
	LocalVector<Knock> knocks;
	double time = 0;
	Vector3 value;

	static inline real_t player_scale = 1;
	static inline bool player_chose = false;

public:
	// The player's setting (PlayerSettings "video/camera_shake"). Until they chose, a system that asks for less motion turns it off.
	static void set_player_scale(real_t p_scale, bool p_chosen);
	static real_t get_player_scale();

	bool is_active() const { return !knocks.is_empty(); }
	void add(real_t p_strength, double p_duration);
	void stop();
	// Moves on, and returns how far to each of three directions, within plus and minus the strength.
	Vector3 step(double p_delta);
	Vector3 get_value() const { return value; }
};
