/**************************************************************************/
/*  metahuman_corrective_normals.h                                        */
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
#include "core/variant/array.h"
#include "core/variant/typed_array.h"

// Normals for a posed face.
//
// A skinned normal only turns with its bones. The MetaHuman face is moved by joints alone, so where
// a fold opens out (the upper eyelid as it closes) the joints slide neighboring vertices apart and
// the stored normals end up pointing into the surface: the closed lid renders as a dark red band.
// Unreal recomputes the face's normals after skinning. Here they are computed once, at import, for
// the rig poses that need them, and stored as blend shapes that MetaHumanRig drives.

// Returns the blend shape arrays (vertex, normal, tangent) of one pose, for a surface in
// `Mesh::BLEND_SHAPE_MODE_NORMALIZED`: positions are the surface's own, and normals and tangents
// are what has to go into skinning for the result to follow the posed surface. `p_arrays` is a
// triangle surface with bones and weights, `p_pose` the skin matrix of each bone in that pose.
// Returns an empty array for a surface it cannot read.
Array metahuman_corrective_normals(const Array &p_arrays, const Vector<Transform3D> &p_pose);
