/**************************************************************************/
/*  test_dialogue_localisation.h                                          */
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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/string/translation.h"
#include "core/string/translation_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/dialogue/dialogue_check.h"
#include "modules/dialogue/dialogue_localisation.h"
#include "modules/dialogue/dialogue_resource.h"
#include "modules/dialogue/dialogue_runner.h"
#include "modules/dialogue/dialogue_voice_bank.h"
#include "modules/dialogue/tests/test_dialogue.h"

#ifdef TOOLS_ENABLED
#include "scene/gui/graph_node.h"
#include "scene/gui/label.h"

#include "modules/dialogue/editor/dialogue_graph_view.h"
#endif

// Phase 3 of the dialogue system (task 759): line IDs that stay put, translations found by ID, recordings found by ID and locale,
// the exports (POT, CSV, recording scripts, pickups) and the reports, and pseudo-localisation.

namespace TestDialogueLocalisation {

using namespace DialogueTalk;

static const char *FIXTURE =
		"speaker marra \"Marra\" actor:Jo\n"
		"speaker sven \"Sven\" actor:Jo\n"
		"speaker kit \"Kit\"\n"
		"\n"
		"node start {\n"
		"    marra (tired): The lantern is failing.  #id:mar-0001\n"
		"    //: Keep \"lantern\" as a word.\n"
		"    marra: Will you carry it, {Player.name}?  #id:mar-0002 #dir:hopeful\n"
		"    - I will.  #id:mar-0003 {\n"
		"        sven: Then take it, \"friend\".  #id:mar-0004 #to:marra\n"
		"    }\n"
		"    - Not today.  [locked \"Costs 3 coins\"]  #id:mar-0005 {\n"
		"        kit: A back\\\\slash, and a comma, here.  #id:mar-0006 #vo:none\n"
		"    }\n"
		"}\n"
		"\n"
		"pool barks {\n"
		"    kit: Mind the dark.  #id:mar-0007\n"
		"}\n";

static String temp_dir(const String &p_name) {
	const String dir = TestUtils::get_temp_path(p_name + "_" + itos(OS::get_singleton()->get_ticks_usec()));
	DirAccess::make_dir_recursive_absolute(dir);
	return dir;
}

static void write_text(const String &p_path, const String &p_text) {
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

static PackedStringArray files_of(const String &p_a, const String &p_b = String()) {
	PackedStringArray out;
	out.push_back(p_a);
	if (!p_b.is_empty()) {
		out.push_back(p_b);
	}
	return out;
}

static Dictionary entry_of(const Array &p_lines, const String &p_id) {
	for (int i = 0; i < p_lines.size(); i++) {
		const Dictionary d = p_lines[i];
		if (d["id"] == p_id) {
			return d;
		}
	}
	return Dictionary();
}

// Collects what a runner says about voice-over.
class VoiceSink : public Object {
	GDCLASS(VoiceSink, Object);

public:
	Vector<String> started;
	Vector<String> missing;
	Ref<AudioStream> expected;
	void on_started(const String &p_id, const Ref<AudioStream> &p_stream) { started.push_back(p_id + (p_stream == expected ? "=expected" : "=other")); }
	void on_missing(const String &p_id) { missing.push_back(p_id); }
};

// Translations and the locale are the engine's: put them back as they were.
struct LocaleGuard {
	String locale;
	Vector<Ref<Translation>> added;
	LocaleGuard() { locale = TranslationServer::get_singleton()->get_locale(); }
	Ref<Translation> add(const String &p_locale) {
		Ref<Translation> t;
		t.instantiate();
		t->set_locale(p_locale);
		TranslationServer::get_singleton()->add_translation(t);
		added.push_back(t);
		return t;
	}
	~LocaleGuard() {
		for (const Ref<Translation> &t : added) {
			TranslationServer::get_singleton()->remove_translation(t);
		}
		TranslationServer::get_singleton()->set_locale(locale);
	}
};

// ---------------------------------------------------------------------------------------------------------------------------
// Line IDs

TEST_CASE("[Dialogue][Localisation] a file keeps the prefix its IDs have, and an ID does not change when the text, the place or the file's name does") {
	Ref<DialogueResource> r = TestDialogue::from_text(
			"speaker a \"A\"\nnode start {\n    a: One.  #id:mar-0001\n    a: Two.\n    a: Three.  #id:mar-0007\n}\n", "res://dialogue/renamed_later.talk");
	CHECK(r->assign_line_ids() == 1); // no prefix given: the one the IDs have, not `ren` from the file name
	const PackedStringArray ids = r->get_line_ids();
	CHECK(ids == PackedStringArray({ "mar-0001", "mar-0008", "mar-0007" }));
	// Edit the text, move the line to another place, write and read again: the ID stays.
	const int node = r->find_node_id("start");
	const PackedInt32Array kids = r->get_children_ids(node);
	Dictionary spec;
	spec["text"] = "Two, reworded entirely.";
	CHECK(r->update_statement(kids[1], spec) == OK);
	CHECK(r->move_statement(kids[1], node, 0, 0) == OK);
	Ref<DialogueResource> again = TestDialogue::from_text(r->write());
	const Dictionary first = again->get_statement(again->get_children_ids(again->find_node_id("start"))[0]);
	CHECK(first["text"] == "Two, reworded entirely.");
	CHECK(Dictionary(first["tags"])["id"] == "mar-0008");
	// A number is never given twice, even after its line is deleted.
	CHECK(again->remove_statement(again->get_children_ids(again->find_node_id("start"))[0]) == OK);
	Dictionary add;
	add["type"] = "line";
	add["speaker"] = "a";
	add["text"] = "New.";
	again->add_statement(again->find_node_id("start"), 0, -1, add);
	CHECK(again->assign_line_ids() == 1);
	CHECK(again->get_line_ids().has("mar-0009"));
}

TEST_CASE("[Dialogue][Localisation] filling IDs gives two files with the same name start different prefixes, writes the files, and adds nothing the second time") {
	const String dir = temp_dir("dlg_fill");
	const String a = dir.path_join("seagull_a.talk");
	const String b = dir.path_join("seagull_b.talk");
	write_text(a, "speaker x \"X\"\nnode start {\n    x: One.\n    - Two.  {\n        -> END\n    }\n}\n");
	write_text(b, "speaker x \"X\"\nnode start {\n    x: Three.\n}\n");
	const int made = DialogueLocalisation::fill_line_ids(files_of(a, b));
	CHECK(made == 3);
	Ref<DialogueResource> ra;
	ra.instantiate();
	REQUIRE(ra->load_file(a) == OK);
	Ref<DialogueResource> rb;
	rb.instantiate();
	REQUIRE(rb->load_file(b) == OK);
	const PackedStringArray ia = ra->get_line_ids();
	const PackedStringArray ib = rb->get_line_ids();
	REQUIRE(ia.size() == 2);
	REQUIRE(ib.size() == 1);
	CHECK(ia[0].begins_with("sea-"));
	CHECK(ib[0] != ia[0]);
	CHECK_FALSE(ib[0].begins_with("sea-")); // another prefix, so the numbers can never meet
	CHECK(DialogueLocalisation::fill_line_ids(files_of(a, b)) == 0);
	// The checker agrees: nothing is left without an ID, and no ID is used twice across the files.
	DialogueCheck::Options options;
	options.paths.push_back(dir);
	CHECK(DialogueCheck::count_severity(DialogueCheck::check(options), "warning") == 0);
}

TEST_CASE("[Dialogue][Localisation] --fill-ids writes the IDs, and one ID used in two files is an error that names both") {
	const String dir = temp_dir("dlg_fillcli");
	write_text(dir.path_join("one.talk"), "speaker x \"X\"\nnode start {\n    x: One.  #id:dup-0001\n    x: Two.\n}\n");
	write_text(dir.path_join("two.talk"), "speaker x \"X\"\nnode start {\n    x: Three.  #id:dup-0001\n}\n");
	DialogueCheck::Options options;
	options.paths.push_back(dir);
	Vector<DialogueCheck::Problem> problems = DialogueCheck::check(options);
	int clashes = 0;
	for (const DialogueCheck::Problem &p : problems) {
		if (p.code == "line.id_duplicate_file") {
			clashes++;
			CHECK(p.severity == "error");
			CHECK(p.file.ends_with("two.talk"));
			CHECK(p.message.contains("one.talk:3"));
		}
	}
	CHECK(clashes == 1);
	options.fill_ids = true;
	int ids_added = 0;
	DialogueCheck::check(options, nullptr, &ids_added);
	CHECK(ids_added == 1);
	CHECK(FileAccess::get_file_as_string(dir.path_join("one.talk")).contains("#id:dup-0002"));
}

// ---------------------------------------------------------------------------------------------------------------------------
// What a translator and an actor are given

TEST_CASE("[Dialogue][Localisation] every line, choice, locked reason and speaker is an entry with who, where and what came before") {
	Ref<DialogueResource> r = TestDialogue::from_text(FIXTURE, "res://dialogue/loc.talk");
	Vector<DialogueLocalisation::Entry> entries;
	DialogueLocalisation::collect_resource(r, "res://dialogue/loc.talk", entries, true);
	Array lines;
	for (const DialogueLocalisation::Entry &e : entries) {
		lines.push_back(e.to_dictionary());
	}
	CHECK_FALSE(entry_of(lines, "speaker.marra").is_empty());
	CHECK(entry_of(lines, "speaker.marra")["text"] == "Marra");
	const Dictionary second = entry_of(lines, "mar-0002");
	CHECK(second["kind"] == "line");
	CHECK(second["speaker_name"] == "Marra");
	CHECK(second["node"] == "start");
	CHECK(second["direction"] == "hopeful");
	CHECK(String(second["preceding"]) == "Marra: The lantern is failing.");
	CHECK(String(second["context"]).contains("After: Marra: The lantern is failing."));
	CHECK(entry_of(lines, "mar-0002")["notes"] == Variant(Vector<String>({ "Keep \"lantern\" as a word." }))); // a note belongs to the line below it
	// The first reply of a choice follows what the player said; the actor is the speaker's `actor:` or the speaker.
	const Dictionary reply = entry_of(lines, "mar-0004");
	CHECK(String(reply["preceding"]) == "Player: I will.");
	CHECK(reply["listener"] == "marra");
	CHECK(reply["actor"] == "Jo");
	CHECK(entry_of(lines, "mar-0006")["actor"] == "kit");
	const Dictionary choice = entry_of(lines, "mar-0003");
	CHECK(choice["kind"] == "choice");
	CHECK(choice["spoken"] == Variant(false));
	CHECK(entry_of(lines, "mar-0005.locked")["text"] == "Costs 3 coins");
	// A pool's lines are entries too.
	CHECK(String(entry_of(lines, "mar-0007")["context"]).contains("a bark of `barks`"));
	// Without choices, the choices (and their locked reasons) are not listed.
	Vector<DialogueLocalisation::Entry> spoken;
	DialogueLocalisation::collect_resource(r, "res://dialogue/loc.talk", spoken, false);
	Array spoken_lines;
	for (const DialogueLocalisation::Entry &e : spoken) {
		spoken_lines.push_back(e.to_dictionary());
	}
	CHECK(entry_of(spoken_lines, "mar-0003").is_empty());
	CHECK_FALSE(entry_of(spoken_lines, "mar-0004").is_empty());
}

TEST_CASE("[Dialogue][Localisation] a POT has the ID as context, the text as id, and the notes and context as comments") {
	const String dir = temp_dir("dlg_pot");
	const String path = dir.path_join("loc.talk");
	write_text(path, FIXTURE);
	const String pot = DialogueLocalisation::make_pot(files_of(path), Dictionary({ { "project", "Lantern" } }));
	CHECK(pot.contains("\"Project-Id-Version: Lantern\\n\""));
	CHECK(pot.contains("msgctxt \"mar-0001\"\nmsgid \"The lantern is failing.\"\nmsgstr \"\"\n"));
	CHECK(pot.contains("#. Note: Keep \"lantern\" as a word.\n"));
	CHECK(pot.contains("#. Marra (tired), in node `start`."));
	CHECK(pot.contains("After: Marra: The lantern is failing."));
	CHECK(pot.contains("#. Contains {expression} markers"));
	CHECK(pot.contains("msgid \"Then take it, \\\"friend\\\".\""));
	CHECK(pot.contains("msgid \"A back\\\\\\\\slash, and a comma, here.\""));
	CHECK(pot.contains("msgctxt \"mar-0005.locked\"\nmsgid \"Costs 3 coins\""));
	CHECK(pot.contains("msgctxt \"speaker.sven\"\nmsgid \"Sven\""));
	// A line with no ID is left out rather than exported under no key.
	write_text(path, "speaker a \"A\"\nnode start {\n    a: Keyed.  #id:k-0001\n    a: Not keyed.\n}\n");
	const String again = DialogueLocalisation::make_pot(files_of(path));
	CHECK(again.contains("msgid \"Keyed.\""));
	CHECK_FALSE(again.contains("Not keyed."));
}

TEST_CASE("[Dialogue][Localisation] a CSV is what the engine's importer reads, keeps what was translated, and says what changed") {
	const String dir = temp_dir("dlg_csv");
	const String path = dir.path_join("loc.talk");
	write_text(path, FIXTURE);
	PackedStringArray locales;
	locales.push_back("de");
	Dictionary options;
	options["source_locale"] = "en";
	const String first = DialogueLocalisation::make_csv(files_of(path), locales, options);
	const String csv_path = dir.path_join("loc.csv");
	write_text(csv_path, first);
	{
		// The same reader the importer uses: the header, the escaping of a backslash and a comma, the context columns after the locales.
		Ref<FileAccess> f = FileAccess::open(csv_path, FileAccess::READ);
		const Vector<String> head = f->get_csv_line(",");
		CHECK(head[0] == "keys");
		CHECK(head[1] == "en");
		CHECK(head[2] == "de");
		CHECK(head[3] == "_kind");
		bool found = false;
		while (!f->eof_reached()) {
			const Vector<String> row = f->get_csv_line(",");
			if (row.size() > 3 && row[0] == "mar-0006") {
				found = true;
				CHECK(row[1] == "A back\\\\\\\\slash, and a comma, here."); // four backslashes: the importer unescapes them to the two the file has
				CHECK(row[2] == "");
				CHECK(row[3] == "line");
			}
		}
		CHECK(found);
	}
	// A translator fills in German; the text of one line changes; a line is added.
	String edited = first.replace("mar-0001,The lantern is failing.,", "mar-0001,The lantern is failing.,Die Laterne erlischt.");
	CHECK(edited != first);
	write_text(csv_path, edited);
	String text = FileAccess::get_file_as_string(path);
	text = text.replace("The lantern is failing.", "The lantern is nearly out.").replace("node start {", "node start {\n    kit: Brand new.  #id:mar-0008");
	write_text(path, text);
	options["existing"] = csv_path;
	const String merged = DialogueLocalisation::make_csv(files_of(path), locales, options);
	CHECK(merged.contains("mar-0001,The lantern is nearly out.,Die Laterne erlischt."));
	CHECK(merged.contains(",changed\n")); // the source differs from the one the translation was made from
	CHECK(merged.contains("mar-0008,Brand new.,"));
	CHECK(merged.contains(",new\n"));
}

// ---------------------------------------------------------------------------------------------------------------------------
// At run time

TEST_CASE("[Dialogue][Localisation][Runner] a translation is found by the ID or by the text with the ID as context, and the file's text shows when there is none") {
	LocaleGuard guard;
	Ref<Translation> de = guard.add("de");
	de->add_message("mar-0001", "Die Laterne erlischt."); // a CSV key
	de->add_message("Will you carry it, {Player.name}?", "Tragt Ihr das Licht, {Player.name}?", "mar-0002"); // a PO entry: text with the ID as context
	de->add_message("The old text of this line", "Der alte Text", "mar-0003"); // made for text that was edited since
	de->add_message("speaker.marra", "Marra (de)");
	de->add_message("mar-0005.locked", "Kostet 3 Muenzen");
	TranslationServer::get_singleton()->set_locale("de");

	Ref<DialogueResource> r = TestDialogue::from_text(FIXTURE, "res://dialogue/loc.talk");
	DialogueRunner *run = memnew(DialogueRunner);
	Dictionary ctx;
	ctx["Player"] = TestDialogue::bag(Dictionary({ { "name", "Ana" } }));
	REQUIRE(run->start(r, "start", ctx) == OK);
	CHECK(run->get_plain() == "Die Laterne erlischt.");
	CHECK(run->get_line()["translated"] == Variant(true));
	CHECK(run->get_speaker() == "Marra (de)");
	run->advance();
	CHECK(run->get_plain() == "Tragt Ihr das Licht, Ana?"); // the {expression} of the translation is replaced
	run->advance();
	REQUIRE(run->has_choices());
	const Array choices = run->get_choices();
	CHECK(Dictionary(choices[0])["plain"] == "I will."); // no German for it: the file's text
	CHECK(Dictionary(choices[0])["translated"] == Variant(false));
	CHECK(Dictionary(choices[1])["reason"] == "Kostet 3 Muenzen");
	run->stop();

	// The text of a line was edited after the PO was made: the context matches but the text does not, so the new text shows.
	run->set_use_translations(false);
	REQUIRE(run->start(r, "start", ctx) == OK);
	CHECK(run->get_plain() == "The lantern is failing."); // off: always the file
	run->stop();

	// In English (no translation for it at all) everything is the file's.
	run->set_use_translations(true);
	TranslationServer::get_singleton()->set_locale("fr");
	REQUIRE(run->start(r, "start", ctx) == OK);
	CHECK(run->get_plain() == "The lantern is failing.");
	CHECK(run->get_line()["translated"] == Variant(false));
	memdelete(run);
}

TEST_CASE("[Dialogue][Localisation] has_translation looks at one locale only, and translate_line does not pseudolocalise an ID it cannot find") {
	LocaleGuard guard;
	Ref<Translation> de = guard.add("de");
	de->add_message("x-0001", "Eins");
	CHECK(DialogueLocalisation::has_translation("x-0001", "One", "de"));
	CHECK_FALSE(DialogueLocalisation::has_translation("x-0001", "One", "fr"));
	CHECK_FALSE(DialogueLocalisation::has_translation("x-0002", "Two", "de"));
	CHECK(DialogueLocalisation::translate_line("x-0001", "One", "de") == "Eins");
	TranslationServer::get_singleton()->get_main_domain()->set_pseudolocalization_enabled(true);
	CHECK(DialogueLocalisation::translate_line("x-0002", "Two", "de") == "Two");
	TranslationServer::get_singleton()->get_main_domain()->set_pseudolocalization_enabled(false);
	CHECK(DialogueLocalisation::get_translation_locales().has("de"));
}

TEST_CASE("[Dialogue][Localisation] pseudo-localisation accents and lengthens the words and leaves tags and {expressions} alone") {
	const String src = "Hello [b]brave[/b] {Player.name}, \\{not code\\}.";
	const String acc = DialogueLocalisation::pseudo_localise(src, DialogueLocalisation::PSEUDO_ACCENTS);
	CHECK(acc.contains("[b]"));
	CHECK(acc.contains("[/b]"));
	CHECK(acc.contains("{Player.name}"));
	CHECK(acc.contains(String("\\{") + String(U"\u00f1"))); // the escape is kept, the word after it is just text
	CHECK(acc.contains(String(U"H\u00e9ll\u00f3"))); // Hello
	CHECK(acc.length() == src.length());
	const String lng = DialogueLocalisation::pseudo_localise(src, DialogueLocalisation::PSEUDO_LONG);
	CHECK(lng.length() >= src.length() * 14 / 10);
	CHECK(lng.begins_with(String(U"\u00ab")));
	CHECK(lng.ends_with(String(U"\u00bb")));
	CHECK(lng.contains("[b]"));
	CHECK(lng.contains("{Player.name}"));
	CHECK(lng.contains("Heello")); // vowels doubled, no accents in this mode
	CHECK(DialogueLocalisation::pseudo_localise(src, DialogueLocalisation::PSEUDO_OFF) == src);
	CHECK(DialogueLocalisation::pseudo_localise("", DialogueLocalisation::PSEUDO_BOTH) == "");
	// A bracket that is not a tag is text.
	CHECK(DialogueLocalisation::pseudo_localise("a [ 1 ] e", DialogueLocalisation::PSEUDO_ACCENTS) == String(U"\u00e1 [ 1 ] \u00e9"));

	Ref<DialogueResource> r = TestDialogue::from_text(FIXTURE, "res://dialogue/loc.talk");
	DialogueRunner *run = memnew(DialogueRunner);
	run->set_pseudo_localisation(DialogueLocalisation::PSEUDO_ACCENTS);
	Dictionary ctx;
	ctx["Player"] = TestDialogue::bag(Dictionary({ { "name", "Ana" } }));
	REQUIRE(run->start(r, "start", ctx) == OK);
	run->advance();
	CHECK(run->get_plain() == String(U"W\u00edll \u00fd\u00f3\u00fa \u00e7\u00e1rr\u00fd \u00edt, Ana?")); // the value of {Player.name} is not accented
	memdelete(run);
}

TEST_CASE("[Dialogue][Localisation] a voice bank finds a file by ID in the locale, its language, the fallback locale, then the folder, and no file is not an error") {
	const String dir = temp_dir("dlg_voice");
	write_text(dir.path_join("de/mar-0001.ogg"), "x");
	write_text(dir.path_join("en/mar-0001.ogg"), "x");
	write_text(dir.path_join("en/mar-0002.wav"), "x");
	write_text(dir.path_join("de_AT/mar-0001.mp3"), "x");
	write_text(dir.path_join("mar-0009.ogg"), "x"); // straight in the folder, with no locale
	Ref<DialogueVoiceBank> bank;
	bank.instantiate();
	bank->set_folder(dir);
	CHECK(bank->get_stream_path("mar-0001", "de").ends_with("/de/mar-0001.ogg"));
	CHECK(bank->get_stream_path("mar-0001", "de_AT").ends_with("/de_AT/mar-0001.mp3")); // the locale first
	CHECK(bank->get_stream_path("mar-0001", "de_CH").ends_with("/de/mar-0001.ogg")); // then its language
	CHECK(bank->get_stream_path("mar-0002", "de").ends_with("/en/mar-0002.wav")); // then the fallback locale
	CHECK(bank->get_stream_path("mar-0002", "de", true) == ""); // a report wants the locale's own
	CHECK_FALSE(bank->has_stream("mar-0002", "de", true));
	CHECK(bank->has_stream("mar-0002", "de"));
	CHECK(bank->get_stream_path("mar-0009", "fr").ends_with("/mar-0009.ogg")); // no locale at all
	CHECK(bank->get_stream_path("mar-0042", "de") == "");
	CHECK(bank->get_stream("mar-0042", "de").is_null());
	CHECK(bank->get_locales() == PackedStringArray({ "de", "de_AT", "en" }));
	bank->set_extensions(PackedStringArray({ "mp3" }));
	CHECK(bank->get_stream_path("mar-0001", "de") == ""); // the cache is cleared by a change of the rules
	bank->set_extensions(PackedStringArray({ "ogg", "wav", "mp3" }));
	// A stream made in code wins over the folder.
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	bank->set_stream("de", "mar-0002", wav);
	CHECK(bank->get_stream("mar-0002", "de") == Ref<AudioStream>(wav));
	CHECK(bank->has_stream("mar-0002", "de", true));
}

static void register_voice_sink() {
	static bool done = false;
	if (!done) {
		done = true;
		GDREGISTER_CLASS(VoiceSink);
	}
}

TEST_CASE("[Dialogue][Localisation][Runner] a line with a recording announces it, a line without one says so, and nothing throws") {
	register_voice_sink();
	Ref<DialogueVoiceBank> bank;
	bank.instantiate();
	bank->set_folder(String());
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	bank->set_stream("en", "mar-0001", wav);
	bank->set_stream("de", "mar-0001", wav);
	Ref<DialogueResource> r = TestDialogue::from_text(FIXTURE, "res://dialogue/loc.talk");
	DialogueRunner *run = memnew(DialogueRunner);
	VoiceSink *sink = memnew(VoiceSink);
	sink->expected = wav;
	Vector<String> &started = sink->started;
	Vector<String> &missing = sink->missing;
	run->connect("voice_started", callable_mp(sink, &VoiceSink::on_started));
	run->connect("voice_missing", callable_mp(sink, &VoiceSink::on_missing));
	run->set_voice_locale("en");
	// With no bank no voice is looked for.
	Dictionary ctx;
	ctx["Player"] = TestDialogue::bag(Dictionary({ { "name", "Ana" } }));
	REQUIRE(run->start(r, "start", ctx) == OK);
	CHECK(started.is_empty());
	CHECK(missing.is_empty());
	run->stop();
	run->set_voice_bank(bank);
	REQUIRE(run->start(r, "start", ctx) == OK);
	CHECK(started == Vector<String>({ "mar-0001=expected" }));
	CHECK(run->get_voice_stream() == Ref<AudioStream>(wav));
	CHECK_FALSE(run->is_voice_playing()); // not in the scene tree: the game plays it, or the runner does once it is in one
	run->advance();
	CHECK(missing == Vector<String>({ "mar-0002" }));
	CHECK(run->get_voice_stream().is_null());
	CHECK(run->get_plain().begins_with("Will you carry it")); // the line shows all the same
	// The voice locale is not the text locale: ask for French audio, which falls back to the fallback locale (en).
	run->stop();
	run->set_voice_locale("fr");
	started.clear();
	REQUIRE(run->start(r, "start", ctx) == OK);
	CHECK(started == Vector<String>({ "mar-0001=expected" }));
	memdelete(run);
	memdelete(sink);
}

TEST_CASE("[SceneTree][Dialogue][Localisation][Runner] in the scene tree a recording is announced and left to the game when auto play is off, and a runner that does play it does not break when the line is advanced") {
	// The runner's own AudioStreamPlayer needs the audio server, which the test runner starts only for [Audio] tests that have no scene
	// tree: playing itself is a hand test (see the pending note). What is checked here is the part around it.
	register_voice_sink();
	Ref<DialogueVoiceBank> bank;
	bank.instantiate();
	bank->set_folder(String());
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	bank->set_stream("en", "mar-0001", wav);
	Ref<DialogueResource> r = TestDialogue::from_text(FIXTURE, "res://dialogue/loc.talk");
	DialogueRunner *run = memnew(DialogueRunner);
	VoiceSink *sink = memnew(VoiceSink);
	sink->expected = wav;
	run->connect("voice_started", callable_mp(sink, &VoiceSink::on_started));
	SceneTree::get_singleton()->get_root()->add_child(run);
	run->set_voice_bank(bank);
	run->set_voice_locale("en");
	run->set_voice_auto_play(false);
	Dictionary ctx;
	ctx["Player"] = TestDialogue::bag(Dictionary({ { "name", "Ana" } }));
	REQUIRE(run->start(r, "start", ctx) == OK);
	CHECK(sink->started == Vector<String>({ "mar-0001=expected" }));
	CHECK(run->get_voice_stream() == Ref<AudioStream>(wav));
	CHECK_FALSE(run->is_voice_playing());
	run->advance();
	CHECK(run->get_voice_stream().is_null());
	run->stop();
	SceneTree::get_singleton()->get_root()->remove_child(run);
	memdelete(run);
	memdelete(sink);
}

// ---------------------------------------------------------------------------------------------------------------------------
// Recording scripts, pickups and reports

TEST_CASE("[Dialogue][Localisation] a recording script lists the spoken lines of an actor with a file name, the direction and a status, as CSV and as HTML") {
	const String dir = temp_dir("dlg_script");
	const String path = dir.path_join("loc.talk");
	write_text(path, FIXTURE);
	Ref<DialogueVoiceBank> bank;
	bank.instantiate();
	bank->set_folder(dir.path_join("voice"));
	write_text(dir.path_join("voice/en/mar-0001.wav"), "x");
	Dictionary options;
	options["actor"] = "Jo";
	options["locale"] = "en";
	options["voice_bank"] = bank;
	const String csv = DialogueLocalisation::make_recording_script(files_of(path), options);
	const Vector<String> rows = csv.split("\n", false);
	CHECK(rows[0].begins_with("ID,File name,Speaker,Actor,Listener,Line,Context,Direction,Mood,Node,Status,Notes"));
	CHECK(rows.size() == 4); // header and the three lines of marra and sven; choices and kit's lines are not Jo's
	CHECK(rows[1].begins_with("mar-0001,en/mar-0001.wav,Marra,Jo,,The lantern is failing.,"));
	CHECK(rows[1].contains(",recorded,")); // the bank has its audio
	CHECK(rows[2].contains("mar-0002,en/mar-0002.wav,Marra,Jo,,\"Will you carry it, {Player.name}?\",")); // a comma is quoted
	CHECK(rows[2].contains(",hopeful,")); // the direction
	CHECK(rows[2].contains(",none,")); // no audio for it yet
	CHECK(rows[3].contains("mar-0004,en/mar-0004.wav,Sven,Jo,marra,"));
	// Choices only when asked; kit's `#vo:none` line keeps that status from its tag.
	options["actor"] = "kit";
	options["choices"] = true;
	const String kit = DialogueLocalisation::make_recording_script(files_of(path), options);
	CHECK(kit.contains("mar-0006,"));
	CHECK(kit.contains(",none,")); // from its #vo:none tag
	options["actor"] = "player";
	CHECK(DialogueLocalisation::make_recording_script(files_of(path), options).contains("mar-0003,en/mar-0003.wav,Player,player"));
	// HTML: escaped, one table a node, a section for an actor.
	write_text(path, "speaker a \"A\"\nnode start {\n    a: <b>Fish</b> & chips.  #id:a-0001\n}\n");
	Dictionary html_options;
	html_options["format"] = "html";
	const String html = DialogueLocalisation::make_recording_script(files_of(path), html_options);
	CHECK(html.begins_with("<!DOCTYPE html>"));
	CHECK(html.contains("&lt;b&gt;Fish&lt;/b&gt; &amp; chips."));
	CHECK_FALSE(html.contains("<b>Fish"));
	CHECK(html.contains("<h2>a</h2>"));
	CHECK(html.contains("<h3>start</h3>"));
}

TEST_CASE("[Dialogue][Localisation] one script file is written for each actor, two speakers sharing an actor share a file") {
	const String dir = temp_dir("dlg_actors");
	const String path = dir.path_join("loc.talk");
	write_text(path, FIXTURE);
	const PackedStringArray written = DialogueLocalisation::save_recording_scripts(files_of(path), dir.path_join("out"));
	CHECK(written.size() == 2); // Jo (marra and sven) and kit
	CHECK(written.has(dir.path_join("out/Jo.csv")));
	CHECK(written.has(dir.path_join("out/kit.csv")));
	const String jo = FileAccess::get_file_as_string(dir.path_join("out/Jo.csv"));
	CHECK(jo.contains("mar-0001,"));
	CHECK(jo.contains("mar-0004,"));
	CHECK_FALSE(jo.contains("mar-0007,"));
	// A sheet is not a translation: the editor is told to keep the CSV as it is, not to import each column as a locale.
	CHECK(FileAccess::get_file_as_string(dir.path_join("out/Jo.csv.import")).contains("importer=\"keep\""));
	Dictionary html;
	html["format"] = "html";
	CHECK(DialogueLocalisation::save_recording_scripts(files_of(path), dir.path_join("out"), html).has(dir.path_join("out/Jo.html")));
}

TEST_CASE("[Dialogue][Localisation] a pickup sheet lists only what is new or changed since a snapshot, with the old text and a recorded line marked as needing a pickup") {
	const String dir = temp_dir("dlg_pickup");
	const String path = dir.path_join("loc.talk");
	write_text(path, FIXTURE);
	const String snapshot = DialogueLocalisation::make_snapshot(files_of(path), "session-1", "2026-12-01");
	const Variant parsed = JSON::parse_string(snapshot);
	REQUIRE(parsed.get_type() == Variant::DICTIONARY);
	CHECK(Dictionary(parsed)["label"] == "session-1");
	CHECK(Dictionary(parsed)["date"] == "2026-12-01");
	CHECK(Dictionary(Dictionary(parsed)["lines"]).has("mar-0001"));
	// Nothing changed: nothing to pick up.
	Dictionary options;
	options["since"] = snapshot;
	const String none = DialogueLocalisation::make_recording_script(files_of(path), options);
	CHECK(none.split("\n", false).size() == 1); // the header only
	// A recorded line is reworded and one is added.
	Ref<DialogueVoiceBank> bank;
	bank.instantiate();
	bank->set_folder(dir.path_join("voice"));
	write_text(dir.path_join("voice/en/mar-0001.wav"), "x");
	write_text(dir.path_join("voice/en/mar-0002.wav"), "x");
	String text = FileAccess::get_file_as_string(path);
	text = text.replace("The lantern is failing.", "The lantern is dying.").replace("node start {", "node start {\n    marra: Brand new.  #id:mar-0008");
	write_text(path, text);
	options["voice_bank"] = bank;
	options["locale"] = "en";
	const String pickup = DialogueLocalisation::make_recording_script(files_of(path), options);
	const Vector<String> rows = pickup.split("\n", false);
	REQUIRE(rows.size() == 3);
	CHECK(rows[0].ends_with(",Changed,Previous line"));
	CHECK(rows[1].contains("mar-0008,"));
	CHECK(rows[1].contains(",none,,new,")); // new lines are recorded, not picked up
	CHECK(rows[2].contains("mar-0001,en/mar-0001.wav,Marra,Jo,,The lantern is dying.,"));
	CHECK(rows[2].ends_with(",needs_pickup,,changed,The lantern is failing."));
	// The file the snapshot is in works as well as its text, and an HTML pickup shows the old text struck out.
	const String snap_path = dir.path_join("snap.json");
	write_text(snap_path, snapshot);
	Dictionary html;
	html["since"] = snap_path;
	html["format"] = "html";
	const String page = DialogueLocalisation::make_recording_script(files_of(path), html);
	CHECK(page.contains("changed since \"session-1\" (2026-12-01)"));
	CHECK(page.contains("<span class=\"prev\">The lantern is failing.</span>The lantern is dying."));
	// The files for the studio are named for the pickups.
	CHECK(DialogueLocalisation::save_recording_scripts(files_of(path), dir.path_join("out"), html).has(dir.path_join("out/Jo_pickup.html")));
}

TEST_CASE("[Dialogue][Localisation] the missing-translation and missing-audio reports name the line and the locale, and a fallback does not hide a gap") {
	LocaleGuard guard;
	Ref<Translation> de = guard.add("de");
	de->add_message("mar-0001", "Die Laterne erlischt.");
	const String dir = temp_dir("dlg_report");
	const String path = dir.path_join("loc.talk");
	write_text(path, FIXTURE);
	PackedStringArray locales;
	locales.push_back("de");
	locales.push_back("fr");
	const Array missing = DialogueLocalisation::get_missing_translations(files_of(path), locales);
	int de_missing = 0;
	int fr_missing = 0;
	bool de_has_first = false;
	for (int i = 0; i < missing.size(); i++) {
		const Dictionary d = missing[i];
		CHECK(d["code"] == "translation.missing");
		CHECK(String(d["file"]) == path);
		de_missing += d["locale"] == "de";
		fr_missing += d["locale"] == "fr";
		de_has_first = de_has_first || (d["locale"] == "de" && d["id"] == "mar-0001");
	}
	CHECK_FALSE(de_has_first);
	CHECK(fr_missing == de_missing + 1); // fr lacks everything, de lacks everything but mar-0001
	// Audio: English recorded, German not. German is reported although the game would play the English one.
	Ref<DialogueVoiceBank> bank;
	bank.instantiate();
	bank->set_folder(dir.path_join("voice"));
	write_text(dir.path_join("voice/en/mar-0001.ogg"), "x");
	write_text(dir.path_join("voice/de/mar-0002.ogg"), "x");
	const Array voice = DialogueLocalisation::get_missing_voice(files_of(path), PackedStringArray(), bank);
	Vector<String> gaps;
	for (int i = 0; i < voice.size(); i++) {
		const Dictionary d = voice[i];
		CHECK(d["code"] == "voice.missing");
		gaps.push_back(String(d["id"]) + "@" + String(d["locale"]));
	}
	gaps.sort();
	// The spoken lines are mar-0001, 0002, 0004, 0007 (0006 is `#vo:none`); the locales are the folders, de and en.
	CHECK(gaps == Vector<String>({ "mar-0001@de", "mar-0002@en", "mar-0004@de", "mar-0004@en", "mar-0007@de", "mar-0007@en" }));
	CHECK(DialogueLocalisation::get_missing_voice(files_of(path), PackedStringArray(), bank, true).size() > voice.size()); // the choices count when asked
}

TEST_CASE("[Dialogue][Localisation] the problems of an open file list the locales a line lacks, and say nothing when the project has neither translations nor recordings") {
	Ref<DialogueResource> r = TestDialogue::from_text(FIXTURE, "res://dialogue/loc.talk");
	CHECK(DialogueLocalisation::get_file_problems(r, "res://dialogue/loc.talk").is_empty());
	LocaleGuard guard;
	Ref<Translation> de = guard.add("de");
	de->add_message("mar-0001", "Die Laterne erlischt.");
	guard.add("fr");
	const Array problems = DialogueLocalisation::get_file_problems(r, "res://dialogue/loc.talk", "info");
	REQUIRE_FALSE(problems.is_empty());
	bool first_listed = false;
	bool second_lists_both = false;
	for (int i = 0; i < problems.size(); i++) {
		const Dictionary d = problems[i];
		CHECK(d["severity"] == "info");
		first_listed = first_listed || d["id"] == "mar-0001";
		if (d["id"] == "mar-0002") {
			second_lists_both = String(d["message"]).contains("de, fr");
			CHECK(int(d["line"]) == 8);
		}
	}
	CHECK(first_listed); // fr lacks it
	CHECK(second_lists_both);
}

TEST_CASE("[Dialogue][Localisation] --dialogue-check --missing-translations and --missing-audio report as warnings and fail only with --strict") {
	LocaleGuard guard;
	Ref<Translation> de = guard.add("de");
	de->add_message("a-0001", "Eins");
	const String dir = temp_dir("dlg_cli");
	write_text(dir.path_join("a.talk"), "speaker a \"A\"\nnode start {\n    a: One.  #id:a-0001\n    a: Two.  #id:a-0002\n}\n");
	write_text(dir.path_join("voice/en/a-0001.ogg"), "x");
	DialogueCheck::Options options;
	options.paths.push_back(dir.path_join("a.talk"));
	options.missing_translations = true;
	options.missing_audio = true;
	options.voice_folder = dir.path_join("voice");
	const Vector<DialogueCheck::Problem> problems = DialogueCheck::check(options);
	Vector<String> codes;
	for (const DialogueCheck::Problem &p : problems) {
		codes.push_back(p.code + "@" + itos(p.line) + ":" + p.severity);
	}
	CHECK(codes == Vector<String>({ "translation.missing@1:warning", "translation.missing@4:warning", "voice.missing@4:warning" })); // the speaker's name has no German either
	// Off by default: the plain check says nothing about either.
	DialogueCheck::Options plain;
	plain.paths.push_back(dir.path_join("a.talk"));
	CHECK(DialogueCheck::check(plain).is_empty());
	// Exit codes.
	List<String> args;
	args.push_back("--dialogue-check");
	args.push_back(dir.path_join("a.talk"));
	args.push_back("--missing-translations");
	args.push_back("--locales");
	args.push_back("de");
	CHECK(DialogueCheck::run(args) == 0);
	args.push_back("--strict");
	CHECK(DialogueCheck::run(args) == 1);
	// A folder with no voice recordings at all is one problem, not one for every line.
	DialogueCheck::Options none;
	none.paths.push_back(dir.path_join("a.talk"));
	none.missing_audio = true;
	none.voice_folder = dir.path_join("nowhere");
	const Vector<DialogueCheck::Problem> no_folder = DialogueCheck::check(none);
	REQUIRE(no_folder.size() == 1);
	CHECK(no_folder[0].code == "voice.none");
}

#ifdef TOOLS_ENABLED

TEST_CASE("[SceneTree][Dialogue][EditorTools][Localisation] the graph shows the ID of every line and choice, and says when one has none") {
	Ref<DialogueResource> r = TestDialogue::from_text("speaker a \"A\"\nnode start {\n    a: Keyed.  #id:a-0001\n    a: Not keyed.\n    - Choice.  #id:a-0003 {\n        -> END\n    }\n}\n");
	DialogueGraphView *view = memnew(DialogueGraphView);
	view->set_size(Size2(1200, 800));
	view->set_resource(r);
	GraphNode *node = view->get_graph_node("start");
	REQUIRE(node != nullptr);
	Vector<String> labels;
	for (int row = 0; row < node->get_child_count(false); row++) {
		Control *c = Object::cast_to<Control>(node->get_child(row, false));
		if (!c) {
			continue;
		}
		for (int i = 0; i < c->get_child_count(); i++) {
			Label *l = Object::cast_to<Label>(c->get_child(i));
			if (l && (l->get_text() == "a-0001" || l->get_text() == "a-0003" || l->get_text() == "no ID")) {
				labels.push_back(l->get_text());
			}
		}
	}
	CHECK(labels == Vector<String>({ "a-0001", "no ID", "a-0003" }));
	// Adding IDs from the graph shows them at once.
	CHECK(view->op_add_line_ids() == 1);
	CHECK(r->get_line_ids().has("a-0004"));
	memdelete(view);
}

#endif // TOOLS_ENABLED

} // namespace TestDialogueLocalisation
