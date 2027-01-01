/**************************************************************************/
/*  acoustic_material.cpp                                                 */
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

#include "acoustic_material.h"

#include "core/object/class_db.h"
#include "servers/audio/audio_occlusion.h"

void AcousticMaterial::set_transmission(float p_transmission) {
	transmission = CLAMP(p_transmission, 0.0f, 1.0f);
	emit_changed();
}

float AcousticMaterial::get_transmission() const {
	return transmission;
}

void AcousticMaterial::set_cutoff_frequency(float p_cutoff_frequency) {
	cutoff_frequency = CLAMP(p_cutoff_frequency, AudioOcclusion::MIN_CUTOFF_HZ, AudioOcclusion::OPEN_CUTOFF_HZ);
	emit_changed();
}

float AcousticMaterial::get_cutoff_frequency() const {
	return cutoff_frequency;
}

void AcousticMaterial::set_absorption(float p_absorption) {
	absorption = CLAMP(p_absorption, 0.0f, 1.0f);
	emit_changed();
}

float AcousticMaterial::get_absorption() const {
	return absorption;
}

void AcousticMaterial::set_high_frequency_absorption(float p_absorption) {
	high_frequency_absorption = CLAMP(p_absorption, 0.0f, 1.0f);
	emit_changed();
}

float AcousticMaterial::get_high_frequency_absorption() const {
	return high_frequency_absorption;
}

void AcousticMaterial::set_low_frequency_transmission(float p_transmission) {
	low_frequency_transmission = p_transmission < 0.0f ? SAME : MIN(p_transmission, 1.0f);
	emit_changed();
}

float AcousticMaterial::get_low_frequency_transmission() const {
	return low_frequency_transmission;
}

void AcousticMaterial::set_mid_frequency_absorption(float p_absorption) {
	mid_frequency_absorption = p_absorption < 0.0f ? SAME : MIN(p_absorption, 1.0f);
	emit_changed();
}

float AcousticMaterial::get_mid_frequency_absorption() const {
	return mid_frequency_absorption;
}

void AcousticMaterial::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_transmission", "transmission"), &AcousticMaterial::set_transmission);
	ClassDB::bind_method(D_METHOD("get_transmission"), &AcousticMaterial::get_transmission);
	ClassDB::bind_method(D_METHOD("set_cutoff_frequency", "cutoff_frequency"), &AcousticMaterial::set_cutoff_frequency);
	ClassDB::bind_method(D_METHOD("get_cutoff_frequency"), &AcousticMaterial::get_cutoff_frequency);

	ClassDB::bind_method(D_METHOD("set_absorption", "absorption"), &AcousticMaterial::set_absorption);
	ClassDB::bind_method(D_METHOD("get_absorption"), &AcousticMaterial::get_absorption);
	ClassDB::bind_method(D_METHOD("set_high_frequency_absorption", "absorption"), &AcousticMaterial::set_high_frequency_absorption);
	ClassDB::bind_method(D_METHOD("get_high_frequency_absorption"), &AcousticMaterial::get_high_frequency_absorption);

	ClassDB::bind_method(D_METHOD("set_low_frequency_transmission", "transmission"), &AcousticMaterial::set_low_frequency_transmission);
	ClassDB::bind_method(D_METHOD("get_low_frequency_transmission"), &AcousticMaterial::get_low_frequency_transmission);
	ClassDB::bind_method(D_METHOD("set_mid_frequency_absorption", "absorption"), &AcousticMaterial::set_mid_frequency_absorption);
	ClassDB::bind_method(D_METHOD("get_mid_frequency_absorption"), &AcousticMaterial::get_mid_frequency_absorption);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "transmission", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_transmission", "get_transmission");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "low_frequency_transmission", PROPERTY_HINT_RANGE, "-1,1,0.01"), "set_low_frequency_transmission", "get_low_frequency_transmission");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cutoff_frequency", PROPERTY_HINT_RANGE, "40,20000,1,exp,suffix:Hz"), "set_cutoff_frequency", "get_cutoff_frequency");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "absorption", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_absorption", "get_absorption");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mid_frequency_absorption", PROPERTY_HINT_RANGE, "-1,1,0.01"), "set_mid_frequency_absorption", "get_mid_frequency_absorption");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "high_frequency_absorption", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_high_frequency_absorption", "get_high_frequency_absorption");
}
