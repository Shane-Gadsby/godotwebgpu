/**************************************************************************/
/*  metahuman_test_dna.cpp                                                */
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

#include "metahuman_test_dna.h"

#include "../metahuman_riglogic.h"

GODOT_GCC_WARNING_PUSH
GODOT_GCC_WARNING_IGNORE("-Wshadow")
GODOT_GCC_WARNING_IGNORE("-Wnon-virtual-dtor")
#include <dna/BinaryStreamWriter.h>
#include <trio/streams/MemoryStream.h>
GODOT_GCC_WARNING_POP

PackedByteArray metahuman_make_test_dna(int p_lods) {
	const char *controls[] = {
		"eyeLookUpL", "eyeLookDownL", "eyeLookLeftL", "eyeLookRightL",
		"eyeLookUpR", "eyeLookDownR", "eyeLookLeftR", "eyeLookRightR",
		"eyeBlinkL", "eyeBlinkR", "eyeWidenL", "eyeWidenR", "jawOpen", "mouthCornerPullL", "mouthCornerPullR"
	};
	const char *joints[] = { "root", "head", "FACIAL_L_Eye", "FACIAL_R_Eye" };
	const uint16_t parents[] = { 0, 0, 1, 1 };
	const uint16_t joint_indices[] = { 0, 1, 2, 3 };
	const uint16_t control_count = std_size(controls);
	constexpr uint16_t JOINTS = 4;
	constexpr uint16_t ATTRIBUTES = 9;

	auto out = rl4::makeScoped<rl4::MemoryStream>();
	auto writer = rl4::makeScoped<rl4::BinaryStreamWriter>(out.get());
	writer->setName("test");
	writer->setTranslationUnit(dna::TranslationUnit::cm);
	writer->setRotationUnit(dna::RotationUnit::degrees);
	writer->setLODCount(p_lods);
	for (uint16_t i = 0; i < control_count; i++) {
		writer->setRawControlName(i, (String("CTRL_expressions.") + controls[i]).utf8().get_data());
	}
	dna::Vector3 zero[JOINTS] = {};
	// In centimeters, from the parent.
	const dna::Vector3 translations[JOINTS] = { { 0, 0, 0 }, { 0, 160, 0 }, { 3, 4, 9 }, { -3, 4, 9 } };
	for (uint16_t i = 0; i < JOINTS; i++) {
		writer->setJointName(i, joints[i]);
	}
	writer->setJointHierarchy(parents, JOINTS);
	writer->setJointIndices(0, joint_indices, JOINTS);
	for (int i = 0; i < p_lods; i++) {
		writer->setLODJointMapping(i, 0);
	}
	writer->setNeutralJointTranslations(translations, JOINTS);
	writer->setNeutralJointRotations(zero, JOINTS);

	// Euler rotation X and Y of the two eyes, by the eight eye looks. Looking up turns about -X, toward the
	// character's left about +Y.
	const uint16_t inputs[] = { 0, 1, 2, 3, 4, 5, 6, 7 };
	const uint16_t outputs[] = { 2 * ATTRIBUTES + 3, 2 * ATTRIBUTES + 4, 3 * ATTRIBUTES + 3, 3 * ATTRIBUTES + 4 };
	const float values[4][8] = {
		{ -30, 40, 0, 0, 0, 0, 0, 0 },
		{ 0, 0, 42, -37, 0, 0, 0, 0 },
		{ 0, 0, 0, 0, -30, 40, 0, 0 },
		{ 0, 0, 0, 0, 0, 0, 37, -42 },
	};
	const uint16_t lods[] = { 4, 4 };
	const uint16_t eye_joints[] = { 2, 3 };
	writer->setJointRowCount(JOINTS * ATTRIBUTES);
	writer->setJointColumnCount(control_count);
	writer->setJointGroupLODs(0, lods, p_lods);
	writer->setJointGroupInputIndices(0, inputs, 8);
	writer->setJointGroupOutputIndices(0, outputs, 4);
	writer->setJointGroupValues(0, &values[0][0], 32);
	writer->setJointGroupJointIndices(0, eye_joints, 2);
	writer->write();

	PackedByteArray result;
	result.resize(out->size());
	out->seek(0);
	out->read(reinterpret_cast<char *>(result.ptrw()), result.size());
	return result;
}
