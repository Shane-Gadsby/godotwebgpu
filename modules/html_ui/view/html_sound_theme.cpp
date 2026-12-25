/**************************************************************************/
/*  html_sound_theme.cpp                                                  */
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

#include "html_sound_theme.h"

#include "core/config/project_settings.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"

void HtmlSoundTheme::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_sounds", "sounds"), &HtmlSoundTheme::set_sounds);
	ClassDB::bind_method(D_METHOD("get_sounds"), &HtmlSoundTheme::get_sounds);
	ClassDB::bind_method(D_METHOD("set_sound", "name", "stream"), &HtmlSoundTheme::set_sound);
	ClassDB::bind_method(D_METHOD("get_sound", "name"), &HtmlSoundTheme::get_sound);
	ClassDB::bind_method(D_METHOD("has_sound", "name"), &HtmlSoundTheme::has_sound);
	ClassDB::bind_method(D_METHOD("remove_sound", "name"), &HtmlSoundTheme::remove_sound);
	ClassDB::bind_method(D_METHOD("get_sound_names"), &HtmlSoundTheme::get_sound_names);
	ClassDB::bind_method(D_METHOD("set_bus", "bus"), &HtmlSoundTheme::set_bus);
	ClassDB::bind_method(D_METHOD("get_bus"), &HtmlSoundTheme::get_bus);
	ClassDB::bind_method(D_METHOD("set_volume_db", "volume_db"), &HtmlSoundTheme::set_volume_db);
	ClassDB::bind_method(D_METHOD("get_volume_db"), &HtmlSoundTheme::get_volume_db);
	ClassDB::bind_method(D_METHOD("set_min_interval", "msec"), &HtmlSoundTheme::set_min_interval_msec);
	ClassDB::bind_method(D_METHOD("get_min_interval"), &HtmlSoundTheme::get_min_interval_msec);
	ClassDB::bind_method(D_METHOD("set_max_polyphony", "count"), &HtmlSoundTheme::set_max_polyphony);
	ClassDB::bind_method(D_METHOD("get_max_polyphony"), &HtmlSoundTheme::get_max_polyphony);
	ClassDB::bind_static_method("HtmlSoundTheme", D_METHOD("get_active"), &HtmlSoundTheme::get_default);
	// Deprecated name (html_deprecation.h).
	ClassDB::bind_static_method("HtmlSoundTheme", D_METHOD("get_default"), &HtmlSoundTheme::_deprecated_get_default);

	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "sounds"), "set_sounds", "get_sounds");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus"), "set_bus", "get_bus");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_db", PROPERTY_HINT_RANGE, "-80,24,0.1,suffix:dB"), "set_volume_db", "get_volume_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_interval", PROPERTY_HINT_RANGE, "0,2000,1,or_greater,suffix:ms"), "set_min_interval", "get_min_interval");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_polyphony", PROPERTY_HINT_RANGE, "1,16,1"), "set_max_polyphony", "get_max_polyphony");
}

void HtmlSoundTheme::set_sounds(const Dictionary &p_sounds) {
	sounds = p_sounds;
	emit_changed();
}

void HtmlSoundTheme::set_sound(const String &p_name, const Ref<AudioStream> &p_stream) {
	if (p_stream.is_null()) {
		sounds.erase(p_name);
	} else {
		sounds[p_name] = p_stream;
	}
	emit_changed();
}

Ref<AudioStream> HtmlSoundTheme::get_sound(const String &p_name) const {
	if (!sounds.has(p_name)) {
		return Ref<AudioStream>();
	}
	const Variant v = sounds[p_name];
	if (v.get_type() == Variant::STRING) {
		// A path: loaded when first asked for (the resource loader caches it).
		const String path = v;
		if (path.is_empty() || !ResourceLoader::exists(path)) {
			return Ref<AudioStream>();
		}
		return ResourceLoader::load(path, "AudioStream");
	}
	return v;
}

void HtmlSoundTheme::remove_sound(const String &p_name) {
	sounds.erase(p_name);
	emit_changed();
}

PackedStringArray HtmlSoundTheme::get_sound_names() const {
	PackedStringArray names;
	for (const Variant &key : sounds.get_key_list()) {
		names.push_back(key);
	}
	return names;
}

void HtmlSoundTheme::set_bus(const StringName &p_bus) {
	bus = p_bus;
	emit_changed();
}

void HtmlSoundTheme::set_volume_db(float p_db) {
	volume_db = p_db;
	emit_changed();
}

void HtmlSoundTheme::set_min_interval(double p_seconds) {
	min_interval = MAX(0.0, p_seconds);
	emit_changed();
}

void HtmlSoundTheme::set_max_polyphony(int p_count) {
	max_polyphony = MAX(1, p_count);
	emit_changed();
}

Ref<HtmlSoundTheme> HtmlSoundTheme::get_default() {
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/audio/sound_theme")) {
		const String path = GLOBAL_GET("html_ui/audio/sound_theme");
		if (!path.is_empty() && ResourceLoader::exists(path)) {
			return ResourceLoader::load(path, "HtmlSoundTheme");
		}
	}
	return Ref<HtmlSoundTheme>();
}
