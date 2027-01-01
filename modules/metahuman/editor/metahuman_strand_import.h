/**************************************************************************/
/*  metahuman_strand_import.h                                             */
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

#include "core/math/triangle_mesh.h"
#include "core/math/vector3.h"
#include "core/string/ustring.h"
#include "scene/resources/material.h"

class MetaHumanSkinSurface;
class Skeleton3D;

namespace MetaHumanStrandImport {

// For a face groom (brows, lashes, beard, moustache, fuzz), which the face's bones move.
struct FaceGroom {
	const MetaHumanSkinSurface *surface = nullptr; // Head LOD 0, with its skin weights.
	Vector3 head_center;
	float visible_distance = 0.0;
	float visible_margin = 0.0;
};

// For the groom at p_groom_path: builds its MetaHumanStrandData (every strand, with the density grid)
// and adds a MetaHumanStrandHair node under p_skeleton that draws it, taking the colors and widths of the
// groom's ribbon material and standing in for its ribbon and shell meshes (the children of p_skeleton named
// after the groom). p_head is the head's LOD 0, its vertices p_head_scale times meters. p_simulator is the
// groom's MetaHumanHairSimulator as the strand node will see it, or empty. p_hair_width widens the groom
// (MetaHumanGroom::widen_to()). p_material, if given, is the material to take them from, where the ribbon mesh it
// would be on is not made (metahuman/hair/scalp_ribbons).
void add(Skeleton3D *p_skeleton, const String &p_groom_path, float p_hair_width, const Ref<TriangleMesh> &p_head, float p_head_scale, const NodePath &p_simulator, const FaceGroom *p_face = nullptr, const Ref<ShaderMaterial> &p_material = Ref<ShaderMaterial>());

} // namespace MetaHumanStrandImport
