/**************************************************************************/
/*  dialogue_localisation.h                                               */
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

#include "dialogue_resource.h"
#include "dialogue_voice_bank.h"

#include "core/object/ref_counted.h"
#include "core/templates/hash_set.h"

// Line IDs, translations, voice-over and the exports that go with them (task 759). Everything here works from the `#id:` of a line or
// choice, which is the key a translation and a recording are found by:
//
//   * a translation is looked up by the ID (a CSV key), then by the text with the ID as its context (a PO `msgctxt`), and the text in
//     the file is what shows when neither is found;
//   * a recording is found by the ID and the locale (DialogueVoiceBank);
//   * the exports (POT, CSV, recording scripts, a snapshot to take pickups against) and the reports (missing translations, missing
//     audio) are lists of the same entries, so they cannot disagree about what a line is.
class DialogueLocalisation : public RefCounted {
	GDCLASS(DialogueLocalisation, RefCounted);

public:
	enum PseudoMode {
		PSEUDO_OFF = 0,
		PSEUDO_ACCENTS = 1,
		PSEUDO_LONG = 2,
		PSEUDO_BOTH = 3,
	};

	// One string a translator or an actor works on.
	struct Entry {
		String key; // the line ID, `speaker.<id>` for a speaker's name, `<choice id>.locked` for a locked reason
		String kind; // "line", "choice", "locked" or "speaker"
		String file;
		int line = 0;
		int column = 0;
		String speaker_id;
		String speaker_name;
		String group; // who records it: the speaker's `actor:` property, else the speaker's ID
		String node;
		String text;
		String context; // a sentence for the translator: who, where, what comes before
		String preceding; // the line said before it
		String direction; // `#dir:` tag
		String listener; // `#to:` tag
		String mood;
		String vo_status; // `#vo:` tag
		Vector<String> notes;
		bool spoken = false; // a line (not a choice or interface text)

		Dictionary to_dictionary() const;
	};

protected:
	static void _bind_methods();

public:
	// Files.
	static void collect_project_files(const String &p_folder, Vector<String> &r_files);
	static Vector<String> files_from_array(const PackedStringArray &p_files); // an empty array is every `.talk` file of the project

	// The entries of files, in file order. Lines and choices with no ID are left out (r_without_id counts them); an ID used twice is kept
	// once (r_duplicates counts the others). include_choices false leaves out what the player says.
	static void collect(const Vector<String> &p_files, Vector<Entry> &r_entries, bool p_include_choices = true, int *r_without_id = nullptr, int *r_duplicates = nullptr);
	// The same for a file already open (the editor's text, not what is on disk).
	static void collect_resource(const Ref<DialogueResource> &p_resource, const String &p_path, Vector<Entry> &r_entries, bool p_include_choices = true);

	// Translation.
	// What the project's translations say for a line: by the ID, then by the text with the ID as context. p_locale empty is the game's
	// locale. Returns p_text when there is none, and says so in r_found. Pseudolocalisation of the engine is not applied.
	static String translate(const String &p_id, const String &p_text, const String &p_locale = String(), bool *r_found = nullptr);
	static String translate_line(const String &p_id, const String &p_text, const String &p_locale = String()) { return translate(p_id, p_text, p_locale); }
	// True when a translation for exactly that locale (or its language) has the line, with no fallback to another locale.
	static bool has_translation(const String &p_id, const String &p_text, const String &p_locale);
	// The locales the project has translations for, leaving out the one the text is written in (the fallback locale).
	static PackedStringArray get_translation_locales();

	// Pseudo-localisation: accents and extra length that keep BBCode tags and `{expression}` markers as they are.
	static String pseudo_localise(const String &p_text, int p_mode = PSEUDO_BOTH);

	// Line IDs.
	// Gives every line and choice of each file an ID and writes the file back. The prefix of a file is the one its IDs already have, or
	// three letters of its name made different from every other file's. Returns how many IDs were made.
	static int fill_line_ids(const PackedStringArray &p_files = PackedStringArray());
	// A prefix for the IDs of the file at p_path that no other file of the project uses.
	static String unique_prefix(const String &p_path, const Ref<DialogueResource> &p_resource = Ref<DialogueResource>());
	// IDs of p_resource that another file of the project also has: `line.id_duplicate_file` problems.
	static Array get_id_clashes(const Ref<DialogueResource> &p_resource, const String &p_path);

	// Exports.
	static String make_pot(const PackedStringArray &p_files, const Dictionary &p_options = Dictionary());
	static String make_csv(const PackedStringArray &p_files, const PackedStringArray &p_locales, const Dictionary &p_options = Dictionary());
	static String make_recording_script(const PackedStringArray &p_files, const Dictionary &p_options = Dictionary());
	static PackedStringArray save_recording_scripts(const PackedStringArray &p_files, const String &p_folder, const Dictionary &p_options = Dictionary());
	static String make_snapshot(const PackedStringArray &p_files, const String &p_label = String(), const String &p_date = String());

	// Reports. Each is an Array of Dictionaries with `file`, `line`, `column`, `severity`, `code`, `message`, `id`, `locale` and `kind`.
	static Array get_lines(const PackedStringArray &p_files = PackedStringArray(), bool p_include_choices = true);
	static Array get_missing_translations(const PackedStringArray &p_files = PackedStringArray(), const PackedStringArray &p_locales = PackedStringArray());
	static Array get_missing_voice(const PackedStringArray &p_files = PackedStringArray(), const PackedStringArray &p_locales = PackedStringArray(), const Ref<DialogueVoiceBank> &p_bank = Ref<DialogueVoiceBank>(), bool p_include_choices = false);

	// The same reports as one problem for a line (the locales it lacks listed), for the Problems list and the command line, for a
	// file that is open. Empty when the project has no translations and no voice folder, so a project that uses neither sees nothing.
	static Array get_file_problems(const Ref<DialogueResource> &p_resource, const String &p_path, const String &p_severity = "info", const PackedStringArray &p_locales = PackedStringArray(), bool p_translations = true, bool p_voice = true, const Ref<DialogueVoiceBank> &p_bank = Ref<DialogueVoiceBank>(), bool p_include_choices = false);
};

VARIANT_ENUM_CAST(DialogueLocalisation::PseudoMode);
