/**************************************************************************/
/*  metahuman_face_presets.cpp                                            */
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

#include "metahuman_face_presets.h"

#include "core/object/class_db.h"

namespace {

// One control of a preset, named without "CTRL_expressions.". `sides` lists the suffixes the control has,
// comma separated: the preset sets each.
struct PresetControl {
	const char *preset;
	const char *control;
	const char *sides;
	float value;
};

// The values are this project's own, judged on renders. Which muscles make each expression is the Facial
// Action Coding System's (Ekman and Friesen): smile AU6+12, frown AU4+15, surprise AU1+2+5+26, anger
// AU4+5+7+23, sadness AU1+4+15+17. The mouth shapes are the 14 visemes besides silence of the set in Oculus
// Lipsync, a naming many lip sync tools give out.
const PresetControl DEFAULT_PRESETS[] = {
	{ "smile", "mouthCornerPull", "L,R", 0.9f },
	{ "smile", "mouthSharpCornerPull", "L,R", 0.3f },
	{ "smile", "eyeCheekRaise", "L,R", 0.6f },
	{ "smile", "eyeSquintInner", "L,R", 0.25f },
	{ "smile", "mouthStretch", "L,R", 0.15f },
	{ "smile", "mouthUpperLipRaise", "L,R", 0.35f },
	{ "smile", "mouthLowerLipDepress", "L,R", 0.15f },
	{ "smile", "jawOpen", "", 0.05f },

	{ "frown", "browDown", "L,R", 0.7f },
	{ "frown", "browLateral", "L,R", 0.8f },
	{ "frown", "mouthCornerDepress", "L,R", 0.6f },
	{ "frown", "jawChinRaise", "DL,DR", 0.25f },

	{ "surprise", "browRaiseIn", "L,R", 1.0f },
	{ "surprise", "browRaiseOuter", "L,R", 1.0f },
	{ "surprise", "eyeWiden", "L,R", 0.65f },
	{ "surprise", "jawOpen", "", 0.4f },

	{ "anger", "browDown", "L,R", 1.0f },
	{ "anger", "browLateral", "L,R", 1.0f },
	{ "anger", "eyeWiden", "L,R", 0.5f },
	{ "anger", "eyeSquintInner", "L,R", 0.6f },
	{ "anger", "noseWrinkle", "L,R", 0.3f },
	{ "anger", "noseNostrilDilate", "L,R", 0.6f },
	{ "anger", "mouthLipsTighten", "UL,UR,DL,DR", 0.6f },
	{ "anger", "mouthLipsPress", "L,R", 0.5f },
	{ "anger", "jawChinRaise", "DL,DR", 0.3f },
	{ "anger", "mouthCornerDepress", "L,R", 0.2f },

	{ "sadness", "browRaiseIn", "L,R", 1.0f },
	{ "sadness", "browLateral", "L,R", 0.5f },
	{ "sadness", "mouthCornerDepress", "L,R", 0.55f },
	{ "sadness", "jawChinRaise", "DL,DR", 0.45f },

	// Lips shut and pressed.
	{ "viseme_PP", "mouthLipsPress", "L,R", 0.8f },
	{ "viseme_PP", "mouthLipsTogether", "UL,UR,DL,DR", 0.3f },
	{ "viseme_PP", "mouthUpperLipRollIn", "L,R", 0.25f },
	{ "viseme_PP", "mouthLowerLipRollIn", "L,R", 0.25f },
	// The lower lip to the upper teeth.
	{ "viseme_FF", "jawOpen", "", 0.08f },
	{ "viseme_FF", "mouthLowerLipBite", "L,R", 0.6f },
	{ "viseme_FF", "mouthUpperLipRaise", "L,R", 0.2f },
	// The tongue between the teeth.
	{ "viseme_TH", "jawOpen", "", 0.12f },
	{ "viseme_TH", "tongueOut", "", 0.55f },
	{ "viseme_TH", "tongueWide", "", 0.4f },
	{ "viseme_TH", "tongueDown", "", 0.15f },
	{ "viseme_TH", "mouthUpperLipRaise", "L,R", 0.25f },
	// The tongue tip to the ridge behind the teeth.
	{ "viseme_DD", "jawOpen", "", 0.14f },
	{ "viseme_DD", "tongueTipUp", "", 0.7f },
	{ "viseme_DD", "mouthUpperLipRaise", "L,R", 0.25f },
	{ "viseme_DD", "mouthLowerLipDepress", "L,R", 0.08f },
	// The back of the tongue up.
	{ "viseme_kk", "jawOpen", "", 0.2f },
	{ "viseme_kk", "tongueBendUp", "", 0.4f },
	{ "viseme_kk", "mouthUpperLipRaise", "L,R", 0.15f },
	{ "viseme_kk", "mouthLowerLipDepress", "L,R", 0.05f },
	// Teeth close, lips forward.
	{ "viseme_CH", "jawOpen", "", 0.07f },
	{ "viseme_CH", "mouthFunnel", "UL,UR,DL,DR", 0.65f },
	{ "viseme_CH", "mouthLipsPurse", "UL,UR,DL,DR", 0.15f },
	// Teeth close, lips drawn back.
	{ "viseme_SS", "jawOpen", "", 0.03f },
	{ "viseme_SS", "mouthStretch", "L,R", 0.15f },
	{ "viseme_SS", "mouthCornerPull", "L,R", 0.2f },
	{ "viseme_SS", "mouthUpperLipRaise", "L,R", 0.25f },
	{ "viseme_SS", "mouthLowerLipDepress", "L,R", 0.15f },

	{ "viseme_nn", "jawOpen", "", 0.1f },
	{ "viseme_nn", "tongueTipUp", "", 0.55f },
	{ "viseme_nn", "mouthUpperLipRaise", "L,R", 0.1f },

	{ "viseme_RR", "jawOpen", "", 0.15f },
	{ "viseme_RR", "mouthFunnel", "UL,UR,DL,DR", 0.25f },
	{ "viseme_RR", "mouthLipsPurse", "UL,UR,DL,DR", 0.2f },

	{ "viseme_aa", "jawOpen", "", 0.5f },
	{ "viseme_aa", "mouthLowerLipDepress", "L,R", 0.2f },
	{ "viseme_aa", "mouthUpperLipRaise", "L,R", 0.1f },

	{ "viseme_E", "jawOpen", "", 0.2f },
	{ "viseme_E", "mouthStretch", "L,R", 0.25f },
	{ "viseme_E", "mouthCornerPull", "L,R", 0.25f },
	{ "viseme_E", "mouthUpperLipRaise", "L,R", 0.25f },
	{ "viseme_E", "mouthLowerLipDepress", "L,R", 0.08f },

	{ "viseme_I", "jawOpen", "", 0.1f },
	{ "viseme_I", "mouthCornerPull", "L,R", 0.5f },
	{ "viseme_I", "mouthUpperLipRaise", "L,R", 0.2f },
	{ "viseme_I", "mouthLowerLipDepress", "L,R", 0.08f },

	{ "viseme_O", "jawOpen", "", 0.35f },
	{ "viseme_O", "mouthFunnel", "UL,UR,DL,DR", 0.8f },
	{ "viseme_O", "mouthLipsPurse", "UL,UR,DL,DR", 0.25f },

	{ "viseme_U", "jawOpen", "", 0.16f },
	{ "viseme_U", "mouthLipsPurse", "UL,UR,DL,DR", 0.8f },
	{ "viseme_U", "mouthFunnel", "UL,UR,DL,DR", 0.4f },
	{ "viseme_U", "mouthCornerNarrow", "L,R", 0.6f },
};

} // namespace

void MetaHumanFacePresets::set_presets(const Dictionary &p_presets) {
	presets = p_presets;
	emit_changed();
}

Dictionary MetaHumanFacePresets::get_presets() const {
	return presets;
}

PackedStringArray MetaHumanFacePresets::get_preset_names() const {
	PackedStringArray names;
	for (const Variant &key : presets.get_key_list()) {
		names.push_back(key);
	}
	return names;
}

Ref<MetaHumanFacePresets> MetaHumanFacePresets::create_default() {
	Dictionary all;
	for (const PresetControl &entry : DEFAULT_PRESETS) {
		const StringName preset = entry.preset;
		if (!all.has(preset)) {
			all[preset] = Dictionary();
		}
		Dictionary controls = all[preset];
		for (const String &side : String(entry.sides).split(",")) {
			controls[StringName(String("CTRL_expressions.") + entry.control + side)] = entry.value;
		}
	}
	Ref<MetaHumanFacePresets> result;
	result.instantiate();
	result->presets = all;
	return result;
}

void MetaHumanFacePresets::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_presets", "presets"), &MetaHumanFacePresets::set_presets);
	ClassDB::bind_method(D_METHOD("get_presets"), &MetaHumanFacePresets::get_presets);
	ClassDB::bind_method(D_METHOD("get_preset_names"), &MetaHumanFacePresets::get_preset_names);
	ClassDB::bind_static_method("MetaHumanFacePresets", D_METHOD("create_default"), &MetaHumanFacePresets::create_default);

	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "presets"), "set_presets", "get_presets");
}
