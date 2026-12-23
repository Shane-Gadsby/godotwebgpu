/**************************************************************************/
/*  dialogue_voice_bank.h                                                 */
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

#include "dialogue_lipsync_track.h"

#include "core/io/resource.h"
#include "core/templates/hash_map.h"
#include "scene/resources/audio/audio_stream.h"

// Where the recorded audio of a conversation is (task 759): one file per line ID and locale, found by name, never listed one by one.
//
//   <folder>/<locale>/<line id>.<ogg|wav|mp3>      res://dialogue/voice/de/mar-0001.ogg
//
// A locale that has no such file falls back to its language (`de_AT` to `de`), then to `fallback_locale`, then to a file straight in
// the folder with no locale. A line with no audio anywhere is not an error: get_stream() returns null and the game shows its subtitle.
// `streams` holds audio that is not in files (a stream made in code, a test) and wins over the folder.
class DialogueVoiceBank : public Resource {
	GDCLASS(DialogueVoiceBank, Resource);

	String folder;
	String fallback_locale = "en";
	PackedStringArray extensions;
	Dictionary streams; // locale -> { line id -> AudioStream }
	PackedStringArray lipsync_extensions;
	Dictionary lipsync; // locale -> { line id -> DialogueLipSyncTrack }
	mutable HashMap<String, String> path_cache; // "locale/id" -> the file, or "" when there is none

	String _find_path(const String &p_id, const String &p_locale, bool p_exact, const PackedStringArray &p_extensions) const;

protected:
	static void _bind_methods();

public:
	void set_folder(const String &p_folder);
	String get_folder() const { return folder; }
	void set_fallback_locale(const String &p_locale);
	String get_fallback_locale() const { return fallback_locale; }
	void set_extensions(const PackedStringArray &p_extensions);
	PackedStringArray get_extensions() const { return extensions; }
	void set_streams(const Dictionary &p_streams);
	Dictionary get_streams() const { return streams; }

	// The locales to look in for p_locale (empty: the game's locale), best first: the locale, its language, the fallback locale.
	PackedStringArray get_locale_chain(const String &p_locale = String(), bool p_include_fallback = true) const;
	// The file for a line, or an empty string. The locale in the path is the one that was found. p_exact looks only for that locale and
	// its language, which is how a report asks (a line that plays the fallback locale's audio is still missing one for this locale).
	String get_stream_path(const String &p_id, const String &p_locale = String(), bool p_exact = false) const;
	bool has_stream(const String &p_id, const String &p_locale = String(), bool p_exact = false) const;
	// The audio for a line, or null when there is none (never an error).
	Ref<AudioStream> get_stream(const String &p_id, const String &p_locale = String()) const;
	void set_stream(const String &p_locale, const String &p_id, const Ref<AudioStream> &p_stream);
	// Mouth shapes for a line (task 764): a Rhubarb Lip Sync file next to the audio, `<folder>/<locale>/<line id>.tsv` (or .json, .xml), found by the
	// same road as the audio. `lipsync` holds tracks made in code and wins. A line with none gives null: the loudness of the audio is used instead.
	void set_lipsync_extensions(const PackedStringArray &p_extensions);
	PackedStringArray get_lipsync_extensions() const { return lipsync_extensions; }
	void set_lipsync_tracks(const Dictionary &p_tracks) { lipsync = p_tracks; }
	Dictionary get_lipsync_tracks() const { return lipsync; }
	String get_lipsync_path(const String &p_id, const String &p_locale = String()) const;
	bool has_lipsync(const String &p_id, const String &p_locale = String()) const;
	Ref<DialogueLipSyncTrack> get_lipsync(const String &p_id, const String &p_locale = String()) const;
	void set_lipsync(const String &p_locale, const String &p_id, const Ref<DialogueLipSyncTrack> &p_track);

	// The locales that have a folder (or streams) in this bank.
	PackedStringArray get_locales() const;
	// Forgets which files were found: call it after recording files are added while the game runs.
	void clear_cache();

	DialogueVoiceBank();
};
