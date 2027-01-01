/**************************************************************************/
/*  dialogue_voice_bank.cpp                                               */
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

#include "dialogue_voice_bank.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/string/translation_server.h"

DialogueVoiceBank::DialogueVoiceBank() {
	folder = GLOBAL_GET("dialogue/voice/folder");
	extensions.push_back("ogg");
	extensions.push_back("wav");
	extensions.push_back("mp3");
	lipsync_extensions.push_back("tsv");
	lipsync_extensions.push_back("json");
	lipsync_extensions.push_back("xml");
}

void DialogueVoiceBank::set_folder(const String &p_folder) {
	folder = p_folder;
	path_cache.clear();
}

void DialogueVoiceBank::set_fallback_locale(const String &p_locale) {
	fallback_locale = p_locale;
	path_cache.clear();
}

void DialogueVoiceBank::set_extensions(const PackedStringArray &p_extensions) {
	extensions = p_extensions;
	path_cache.clear();
}

void DialogueVoiceBank::set_streams(const Dictionary &p_streams) {
	streams = p_streams;
}

void DialogueVoiceBank::clear_cache() {
	path_cache.clear();
}

PackedStringArray DialogueVoiceBank::get_locale_chain(const String &p_locale, bool p_include_fallback) const {
	PackedStringArray chain;
	const String locale = p_locale.is_empty() ? TranslationServer::get_singleton()->get_locale() : p_locale;
	auto add = [&](const String &p_name) {
		if (!p_name.is_empty() && !chain.has(p_name)) {
			chain.push_back(p_name);
		}
	};
	add(locale);
	const int cut = locale.find_char('_');
	add(cut > 0 ? locale.substr(0, cut) : locale);
	if (p_include_fallback) {
		add(fallback_locale);
	}
	return chain;
}

String DialogueVoiceBank::_find_path(const String &p_id, const String &p_locale, bool p_exact, const PackedStringArray &p_extensions) const {
	if (folder.is_empty() || p_id.is_empty()) {
		return String();
	}
	auto probe = [&](const String &p_dir) {
		for (const String &ext : p_extensions) {
			const String path = p_dir.path_join(p_id + "." + ext);
			// An exported game has no source file: the importer's remap is what exists there.
			if (FileAccess::exists(path) || ResourceLoader::exists(path)) {
				return path;
			}
		}
		return String();
	};
	const PackedStringArray chain = get_locale_chain(p_locale, !p_exact);
	for (const String &loc : chain) {
		const String found = probe(folder.path_join(loc));
		if (!found.is_empty()) {
			return found;
		}
	}
	if (p_exact) {
		// Recordings straight in the folder are the fallback locale's own.
		const String locale = p_locale.is_empty() ? TranslationServer::get_singleton()->get_locale() : p_locale;
		const int cut = locale.find_char('_');
		if (locale != fallback_locale && (cut <= 0 || locale.substr(0, cut) != fallback_locale)) {
			return String();
		}
	}
	return probe(folder);
}

String DialogueVoiceBank::get_stream_path(const String &p_id, const String &p_locale, bool p_exact) const {
	const String locale = p_locale.is_empty() ? TranslationServer::get_singleton()->get_locale() : p_locale;
	const String key = (p_exact ? "=" : "") + locale + "/" + p_id;
	HashMap<String, String>::Iterator it = path_cache.find(key);
	if (it) {
		return it->value;
	}
	const String found = _find_path(p_id, locale, p_exact, extensions);
	path_cache[key] = found;
	return found;
}

Ref<AudioStream> DialogueVoiceBank::get_stream(const String &p_id, const String &p_locale) const {
	const PackedStringArray chain = get_locale_chain(p_locale);
	for (const String &loc : chain) {
		if (streams.has(loc)) {
			const Dictionary per_locale = streams[loc];
			if (per_locale.has(p_id)) {
				const Ref<AudioStream> s = per_locale[p_id];
				if (s.is_valid()) {
					return s;
				}
			}
		}
	}
	const String path = get_stream_path(p_id, p_locale);
	if (path.is_empty()) {
		return Ref<AudioStream>();
	}
	return ResourceLoader::load(path, "AudioStream");
}

bool DialogueVoiceBank::has_stream(const String &p_id, const String &p_locale, bool p_exact) const {
	const PackedStringArray chain = get_locale_chain(p_locale, !p_exact);
	for (const String &loc : chain) {
		if (streams.has(loc)) {
			const Dictionary per_locale = streams[loc];
			if (per_locale.has(p_id)) {
				return true;
			}
		}
	}
	return !get_stream_path(p_id, p_locale, p_exact).is_empty();
}

void DialogueVoiceBank::set_stream(const String &p_locale, const String &p_id, const Ref<AudioStream> &p_stream) {
	Dictionary per_locale = streams.get(p_locale, Dictionary());
	if (p_stream.is_valid()) {
		per_locale[p_id] = p_stream;
	} else {
		per_locale.erase(p_id);
	}
	streams[p_locale] = per_locale;
}

void DialogueVoiceBank::set_lipsync_extensions(const PackedStringArray &p_extensions) {
	lipsync_extensions = p_extensions;
	path_cache.clear();
}

String DialogueVoiceBank::get_lipsync_path(const String &p_id, const String &p_locale) const {
	const String locale = p_locale.is_empty() ? TranslationServer::get_singleton()->get_locale() : p_locale;
	const String key = "lip:" + locale + "/" + p_id;
	HashMap<String, String>::Iterator it = path_cache.find(key);
	if (it) {
		return it->value;
	}
	const String found = _find_path(p_id, locale, false, lipsync_extensions);
	path_cache[key] = found;
	return found;
}

bool DialogueVoiceBank::has_lipsync(const String &p_id, const String &p_locale) const {
	const PackedStringArray chain = get_locale_chain(p_locale);
	for (const String &loc : chain) {
		if (lipsync.has(loc) && Dictionary(lipsync[loc]).has(p_id)) {
			return true;
		}
	}
	return !get_lipsync_path(p_id, p_locale).is_empty();
}

Ref<DialogueLipSyncTrack> DialogueVoiceBank::get_lipsync(const String &p_id, const String &p_locale) const {
	const PackedStringArray chain = get_locale_chain(p_locale);
	for (const String &loc : chain) {
		if (lipsync.has(loc)) {
			const Dictionary per_locale = lipsync[loc];
			if (per_locale.has(p_id)) {
				const Ref<DialogueLipSyncTrack> t = per_locale[p_id];
				if (t.is_valid()) {
					return t;
				}
			}
		}
	}
	const String path = get_lipsync_path(p_id, p_locale);
	if (path.is_empty()) {
		return Ref<DialogueLipSyncTrack>();
	}
	return DialogueLipSyncTrack::load_file(path); // a file that does not parse is reported, and the line falls back to the loudness
}

void DialogueVoiceBank::set_lipsync(const String &p_locale, const String &p_id, const Ref<DialogueLipSyncTrack> &p_track) {
	Dictionary per_locale = lipsync.get(p_locale, Dictionary());
	if (p_track.is_valid()) {
		per_locale[p_id] = p_track;
	} else {
		per_locale.erase(p_id);
	}
	lipsync[p_locale] = per_locale;
}

PackedStringArray DialogueVoiceBank::get_locales() const {
	PackedStringArray out;
	if (!folder.is_empty()) {
		Ref<DirAccess> dir = DirAccess::open(folder);
		if (dir.is_valid()) {
			dir->list_dir_begin();
			String entry = dir->get_next();
			while (!entry.is_empty()) {
				if (dir->current_is_dir() && !entry.begins_with(".")) {
					out.push_back(entry);
				}
				entry = dir->get_next();
			}
			dir->list_dir_end();
		}
	}
	const Array keys = streams.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String k = keys[i];
		if (!out.has(k)) {
			out.push_back(k);
		}
	}
	out.sort();
	return out;
}

void DialogueVoiceBank::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_folder", "folder"), &DialogueVoiceBank::set_folder);
	ClassDB::bind_method(D_METHOD("get_folder"), &DialogueVoiceBank::get_folder);
	ClassDB::bind_method(D_METHOD("set_fallback_locale", "locale"), &DialogueVoiceBank::set_fallback_locale);
	ClassDB::bind_method(D_METHOD("get_fallback_locale"), &DialogueVoiceBank::get_fallback_locale);
	ClassDB::bind_method(D_METHOD("set_extensions", "extensions"), &DialogueVoiceBank::set_extensions);
	ClassDB::bind_method(D_METHOD("get_extensions"), &DialogueVoiceBank::get_extensions);
	ClassDB::bind_method(D_METHOD("set_streams", "streams"), &DialogueVoiceBank::set_streams);
	ClassDB::bind_method(D_METHOD("get_streams"), &DialogueVoiceBank::get_streams);
	ClassDB::bind_method(D_METHOD("get_locale_chain", "locale", "include_fallback"), &DialogueVoiceBank::get_locale_chain, DEFVAL(String()), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("get_stream_path", "line_id", "locale", "exact"), &DialogueVoiceBank::get_stream_path, DEFVAL(String()), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("has_stream", "line_id", "locale", "exact"), &DialogueVoiceBank::has_stream, DEFVAL(String()), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("get_stream", "line_id", "locale"), &DialogueVoiceBank::get_stream, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("set_stream", "locale", "line_id", "stream"), &DialogueVoiceBank::set_stream);
	ClassDB::bind_method(D_METHOD("set_lipsync_extensions", "extensions"), &DialogueVoiceBank::set_lipsync_extensions);
	ClassDB::bind_method(D_METHOD("get_lipsync_extensions"), &DialogueVoiceBank::get_lipsync_extensions);
	ClassDB::bind_method(D_METHOD("set_lipsync_tracks", "tracks"), &DialogueVoiceBank::set_lipsync_tracks);
	ClassDB::bind_method(D_METHOD("get_lipsync_tracks"), &DialogueVoiceBank::get_lipsync_tracks);
	ClassDB::bind_method(D_METHOD("get_lipsync_path", "line_id", "locale"), &DialogueVoiceBank::get_lipsync_path, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("has_lipsync", "line_id", "locale"), &DialogueVoiceBank::has_lipsync, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("get_lipsync", "line_id", "locale"), &DialogueVoiceBank::get_lipsync, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("set_lipsync", "locale", "line_id", "track"), &DialogueVoiceBank::set_lipsync);
	ClassDB::bind_method(D_METHOD("get_locales"), &DialogueVoiceBank::get_locales);
	ClassDB::bind_method(D_METHOD("clear_cache"), &DialogueVoiceBank::clear_cache);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "folder", PROPERTY_HINT_DIR), "set_folder", "get_folder");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "fallback_locale"), "set_fallback_locale", "get_fallback_locale");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "extensions"), "set_extensions", "get_extensions");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "streams"), "set_streams", "get_streams");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "lipsync_extensions"), "set_lipsync_extensions", "get_lipsync_extensions");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "lipsync_tracks"), "set_lipsync_tracks", "get_lipsync_tracks");
}
