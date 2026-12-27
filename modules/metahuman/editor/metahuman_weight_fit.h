/**************************************************************************/
/*  metahuman_weight_fit.h                                                */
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

#include "core/math/transform_3d.h"
#include "core/templates/vector.h"

// Godot skins with at most 8 influences and a MetaHuman head vertex has up to 12. Cutting the weakest and scaling the
// rest up leaves neighbouring vertices millimetres apart in some expressions, which shows as a crumpled surface around
// the mouth. This picks the 8 weights that follow the full set best over the rig's poses instead.
//
// p_bones and p_weights hold p_count influences, strongest first, with weights that sum to one. p_poses holds the skin
// matrix of every bone, one set per pose. r_bones and r_weights take 8 entries.
void metahuman_fit_weights(const Vector3 &p_position, const int *p_bones, const float *p_weights, int p_count, const Vector<Vector<Transform3D>> &p_poses, int *r_bones, float *r_weights);

// The server stores a weight as an unsigned 16-bit fraction, rounding down, so eight weights can lose up to 8/65535 of
// their sum. A vertex 1.6 m from the origin then lands up to 0.2 mm off its neighbours, enough to tilt the small
// triangles of an eyelid. Moves the 8 weights to values that store as integers summing to exactly 65535.
void metahuman_quantize_weights(float *r_weights);
