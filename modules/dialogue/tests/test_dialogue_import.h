/**************************************************************************/
/*  test_dialogue_import.h                                                */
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
#include "core/os/os.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/dialogue/dialogue_import.h"
#include "modules/dialogue/dialogue_resource.h"
#include "modules/dialogue/dialogue_runner.h"
#include "modules/dialogue/tests/test_dialogue.h"

// The importers (task 766): Dialogic timelines, Yarn Spinner scripts, Ink source and an articy:draft export become `.talk` files, keep the line
// IDs the source has, turn conditions and variables into Expressions, and report what they could not convert. The corpus is
// modules/dialogue/examples/import: the Unleashed jam's own `.dtl` files (shortened), and a small sample of each format written for these tests.

namespace TestDialogueImport {

using namespace DialogueTalk;
using TestDialogue::bag;
using TestDialogue::count_problems;
using TestDialogue::from_text;

static Dictionary import_corpus(const String &p_format, const String &p_name, Dictionary p_options = Dictionary()) {
	const String path = "modules/dialogue/examples/import/" + p_name;
	REQUIRE_MESSAGE(FileAccess::exists(path), "the corpus file is read from the repository root: ", path);
	p_options["file"] = path;
	p_options["folder"] = path.get_base_dir();
	return DialogueImporter::convert(p_format, FileAccess::get_file_as_string(path), p_options);
}

static Ref<DialogueResource> result_of(const Dictionary &p_result) {
	return Ref<DialogueResource>(p_result["resource"]);
}

static String source_of(const Dictionary &p_result) {
	return String(p_result["source"]);
}

// The report items with that code.
static Array items_with(const Dictionary &p_result, const String &p_code) {
	Array out;
	const Array report = p_result["report"];
	for (int i = 0; i < report.size(); i++) {
		if (String(Dictionary(report[i])["code"]) == p_code) {
			out.push_back(report[i]);
		}
	}
	return out;
}

static String when_of(const Ref<DialogueResource> &p_res, const String &p_node, int p_nth = 0) {
	int seen = 0;
	const Vector<Stmt *> all = p_res->get_tree().root.size() > 0 ? p_res->get_tree().find_all(ST_NODE) : Vector<Stmt *>();
	for (Stmt *s : all) {
		if (s->name == p_node && seen++ == p_nth) {
			return s->expr;
		}
	}
	return "<no such node>";
}

// What every conversion promises, whatever the format: the text reads back with no errors, writes back the same, and every item of the
// report says where it was, what it was and (unless it is only a note) what to do.
static void check_promises(const Dictionary &p_result, int p_known_errors = 0) {
	const Ref<DialogueResource> res = result_of(p_result);
	REQUIRE(res.is_valid());
	CHECK(bool(p_result["ok"]));
	const Ref<DialogueResource> again = from_text(source_of(p_result));
	// (A jump into another file reads as an error to the checker, and as a warning in the report.)
	CHECK(count_problems(again, "error") == p_known_errors);
	CHECK(again->write() == source_of(p_result));
	const Array report = p_result["report"];
	for (int i = 0; i < report.size(); i++) {
		const Dictionary item = report[i];
		INFO(item["code"]);
		CHECK(!String(item["what"]).is_empty());
		CHECK(!String(item["file"]).is_empty());
		if (String(item["severity"]) != "info") {
			CHECK(!String(item["todo"]).is_empty());
		}
	}
}

// A conversation that plays: the runner, over a context of plain objects.
struct Play {
	DialogueRunner *runner = nullptr;
	Play() { runner = memnew(DialogueRunner); }
	~Play() { memdelete(runner); }
	String plain() const { return runner->get_plain(); }
};

// ---------------------------------------------------------------------------------------------------------------------------
// Dialogic

TEST_CASE("[Dialogue][Import] the jam's seagull_a.dtl becomes a node for each label, with a `when` for the grades it works for") {
	const Dictionary result = import_corpus("dialogic", "dialogic/seagull_a.dtl");
	check_promises(result);
	const Ref<DialogueResource> res = result_of(result);
	CHECK(res->get_node_names() == PackedStringArray({ "intro", "rumour", "scout", "use_box_of_chips", "use_sandwich", "use_bucket_of_fish", "use_packet_of_chips", "use_juicy_fish", "use_shovel", "use_beach_ball", "use_spare_sail", "talk", "use_any" }));
	// `label use box_of_chips great, fine if {mood}==full`: great always, fine only when the mood is full.
	CHECK(when_of(res, "use_box_of_chips") == "grade == \"great\" or (grade == \"fine\" and mood == \"full\")");
	CHECK(when_of(res, "use_sandwich") == "grade == \"fine\" or (grade == \"great\" and mood == \"full\")");
	CHECK(when_of(res, "use_shovel") == "grade == \"hilarious\"");
	CHECK(when_of(res, "intro") == "");
	const String text = source_of(result);
	// `set {mood} = "hungry|full"` is the game's random pick; `if {mood}==hungry speaker: text` is a line with a condition.
	CHECK(text.contains("set mood = [\"hungry\", \"full\"].pick_random()"));
	CHECK(text.contains("[if mood == \"hungry\"]"));
	CHECK(text.contains("[if party == \"yes\"]"));
	CHECK(text.contains("cue show_item_selection"));
	CHECK(text.contains("{picked_item_name}"));
	// The speakers come from the `.dch` character files beside the timeline.
	CHECK(Dictionary(res->get_speakers()["narrator"])["name"] == "Narrator");
	// The labels end where they end: nothing falls into the next one.
	CHECK(!text.contains("-> rumour"));
	CHECK(count_problems(res, "warning", "node.shadowed") == 0);
	// Control: read as a plain Dialogic file, the labels keep their words in their names and there is no `when`.
	Dictionary plain_options;
	plain_options["label_words"] = false;
	const Dictionary plain = import_corpus("dialogic", "dialogic/seagull_a.dtl", plain_options);
	const bool has_label_node = Ref<DialogueResource>(plain["resource"])->has_node("use_box_of_chips");
	CHECK(!has_label_node);
}

TEST_CASE("[Dialogue][Import] the converted jam conversation plays: the node the grade picks starts, and a grade that fits none says so") {
	const Dictionary result = import_corpus("dialogic", "dialogic/seagull_a.dtl");
	const Ref<DialogueResource> res = result_of(result);
	Play p;
	Dictionary context;
	context["grade"] = "great";
	context["mood"] = "hungry";
	CHECK(p.runner->start(res, "use_box_of_chips", context) == OK);
	CHECK(p.plain().begins_with("You throw the"));
	context["grade"] = "hilarious";
	CHECK(p.runner->start(res, "use_box_of_chips", context) == ERR_UNAVAILABLE);
	CHECK(p.runner->start(res, "use_shovel", context) == OK);
	CHECK(p.plain().begins_with("You swing the"));
	// The fine grade of the box of chips needs the full mood.
	context["grade"] = "fine";
	context["mood"] = "hungry";
	CHECK(p.runner->start(res, "use_box_of_chips", context) == ERR_UNAVAILABLE);
	context["mood"] = "full";
	CHECK(p.runner->start(res, "use_box_of_chips", context) == OK);
	// The intro picks a mood and shows the lines that fit it.
	context = Dictionary();
	CHECK(p.runner->start(res, "intro", context) == OK);
	p.runner->advance();
	p.runner->advance();
	p.runner->advance();
	CHECK((p.plain().begins_with("They look like") || p.plain().begins_with("They've clearly")));
}

TEST_CASE("[Dialogue][Import] fog.dtl: a grade list with one condition, a voice that is a character file, and text effects kept") {
	const Dictionary result = import_corpus("dialogic", "dialogic/fog.dtl");
	check_promises(result);
	const Ref<DialogueResource> res = result_of(result);
	CHECK(when_of(res, "use_box_of_chips") == "grade == \"bad\" or (grade == \"great\" and steve == \"yes\")");
	CHECK(Dictionary(res->get_speakers()["overworldly_voice"])["name"] == "Otherworldly Voice");
	CHECK(source_of(result).contains("overworldly_voice: [speed=25]left a bit"));
	// A label of one word is `label intro`: a plain Dialogic label, not the jam's.
	CHECK(res->has_node("intro"));
}

TEST_CASE("[Dialogue][Import] a voice shortcode and a line that continues with a backslash are reported and kept") {
	const Dictionary result = import_corpus("dialogic", "dialogic/voice_timeline.dtl");
	check_promises(result);
	const Ref<DialogueResource> res = result_of(result);
	CHECK(res->has_node("start"));
	const String text = source_of(result);
	CHECK(text.contains("cue voice path=res://data/va/intro.mp3"));
	CHECK(text.contains("[br]I expect you to buy low"));
	CHECK(text.contains("[speed=8]Ahhh yeah"));
	const Array voice = items_with(result, "dialogic.voice");
	REQUIRE(voice.size() == 1);
	CHECK(Dictionary(voice[0])["severity"] == "warning");
	CHECK(int(Dictionary(voice[0])["line"]) == 1);
	CHECK(String(Dictionary(voice[0])["todo"]).contains("line's ID"));
}

TEST_CASE("[Dialogue][Import] a Dialogic timeline: IDs, choices with conditions, if and elif and else, jumps, stage events and shortcodes") {
	const Dictionary result = import_corpus("dialogic", "dialogic/lantern.dtl");
	check_promises(result);
	const Ref<DialogueResource> res = result_of(result);
	const String text = source_of(result);
	CHECK(res->get_node_names() == PackedStringArray({ "start", "keep_going" }));
	// The IDs the file has are kept, and the ones it lacks are made.
	CHECK(res->get_line_ids().has("lan-a1"));
	CHECK(res->get_line_ids().has("lan-c1"));
	CHECK(res->get_line_ids().size() == 10);
	CHECK(text.contains("Marra (tired): The lantern is failing.  #id:lan-a1"));
	// A choice with `[if]` and `[else="disable" alt_text=...]` is shown locked with the reason.
	CHECK(text.contains("- I can buy oil.  [if Player.coins >= 3] [locked \"Costs 3 coins\"]"));
	CHECK(text.contains("set Player.coins -= 3"));
	CHECK(text.contains("set Quest.lantern = \"carried\""));
	CHECK(text.contains("if Quest.lantern == \"carried\" and Player.coins > 0 {"));
	CHECK(text.contains("} else if Player.coins == 0 {"));
	CHECK(text.contains("} else {\n        Sven (grin): Hm."));
	// Dialogic's seconds are the runner's milliseconds.
	CHECK(text.contains("[pause=1500]"));
	CHECK(text.contains("-> lighthouse:stairs"));
	CHECK(text.contains("cue join Sven smile 3 \"animation=Fade In Up\""));
	CHECK(text.contains("cue background path=res://art/cove.png fade=1.0"));
	CHECK(text.contains("cue signal lantern_lit"));
	// A label falls into the next one: the node ends with the jump Dialogic does not write.
	const Stmt *start = res->get_tree().find_top(ST_NODE, "start");
	REQUIRE(start != nullptr);
	CHECK(start->blocks[0][start->blocks[0].size() - 1]->type == ST_JUMP);
	CHECK(start->blocks[0][start->blocks[0].size() - 1]->target == "keep_going");
	// `[end_timeline]` is the end of the conversation.
	CHECK(text.contains("    - Not today.  #id:lan-0005 {\n        -> END"));
	// The report: code that runs game code is a warning, stage events and shortcodes are notes with what the game needs.
	CHECK(items_with(result, "dialogic.call_node").size() == 1);
	CHECK(Dictionary(items_with(result, "dialogic.call_node")[0])["severity"] == "warning");
	CHECK(items_with(result, "dialogic.cue").size() == 4);
	CHECK(items_with(result, "dialogic.pause").size() == 1);
}

TEST_CASE("[Dialogue][Import] a converted Dialogic timeline plays through its choices and its if") {
	const Dictionary result = import_corpus("dialogic", "dialogic/lantern.dtl");
	const Ref<DialogueResource> res = result_of(result);
	Ref<TestDialogue::TestBag> quest = bag();
	Ref<TestDialogue::TestBag> player = bag(Dictionary({ { "coins", 5 } }));
	Dictionary context;
	context["Quest"] = quest;
	context["Player"] = player;
	Play p;
	CHECK(p.runner->start(res, "start", context) == OK);
	CHECK(p.plain() == "The lantern is failing.");
	p.runner->advance();
	CHECK(p.plain() == "Will you carry it?");
	p.runner->advance();
	REQUIRE(p.runner->get_choices().size() == 3);
	CHECK(p.runner->choose(0));
	CHECK(quest->values["lantern"] == "carried");
	p.runner->advance();
	CHECK(p.plain() == "You are rich!");
	// The other branch: no coins.
	player->values["coins"] = 0;
	quest->values["lantern"] = "";
	CHECK(p.runner->start(res, "keep_going", context) == OK);
	CHECK(p.plain() == "Poor, though.");
}

// ---------------------------------------------------------------------------------------------------------------------------
// Yarn

TEST_CASE("[Dialogue][Import] a Yarn script: #line IDs kept, options, if, set, jump, the built-in functions and the commands that become cues") {
	const Dictionary result = import_corpus("yarn", "yarn/lantern.yarn");
	check_promises(result, 1);
	const Ref<DialogueResource> res = result_of(result);
	const String text = source_of(result);
	CHECK(res->get_node_names() == PackedStringArray({ "Start", "Carried", "Shared_Part" }));
	// `#line:mar-0001` is the line's ID, and an ID the file lacks is made.
	for (const char *id : { "mar-0001", "mar-0002", "mar-0003", "mar-0004", "mar-0005", "mar-0010" }) {
		INFO(id);
		CHECK(res->get_line_ids().has(id));
	}
	CHECK(text.contains("marra: The lantern is failing.  #id:mar-0001"));
	CHECK(text.contains("#mood:hopeful"));
	// `$coins` is `coins`; `to` is `=`; `-=` stays; `lt` is `<`.
	CHECK(text.contains("set lantern = \"carried\""));
	CHECK(text.contains("set coins -= 3"));
	CHECK(text.contains("- I can buy oil.  [if coins >= 3]  #id:mar-0005"));
	CHECK(text.contains("if (seen(\"Carried\") > 0) and not dead {"));
	CHECK(text.contains("} else if coins < 1 {"));
	CHECK(text.contains("[if randf() > 0.5]"));
	// Jumps, `<<stop>>`, `<<detour>>`.
	CHECK(text.contains("-> Carried"));
	CHECK(text.contains("-> END"));
	CHECK(text.contains("call Shared"));
	// A node's `when:` header and its position.
	CHECK(when_of(res, "Carried") == "lantern == \"carried\"");
	CHECK(res->has_node_position("Start"));
	CHECK(res->get_node_position("Start") == Vector2(120, 40));
	// A command nobody knows is a cue for the game's handler.
	CHECK(text.contains("cue wait 2"));
	// The report.
	CHECK(items_with(result, "yarn.declare").size() == 1);
	CHECK(items_with(result, "yarn.once").size() == 1);
	CHECK(Dictionary(items_with(result, "yarn.once")[0])["severity"] == "warning");
	CHECK(items_with(result, "yarn.title_renamed").size() == 1);
	CHECK(items_with(result, "yarn.command").size() == 1);
	// `<<detour Shared>>` names a node this file has not got: the checker's finding is in the report, at the Yarn line.
	const Array unknown = items_with(result, "check.target.unknown");
	REQUIRE(unknown.size() == 1);
	CHECK(int(Dictionary(unknown[0])["line"]) == 27);
	CHECK(Dictionary(unknown[0])["severity"] == "warning");
	// Control: with the option that puts every variable in a scope, `coins` is `Vars.coins`.
	Dictionary scoped_options;
	scoped_options["variable_scope"] = "Vars";
	const Dictionary scoped = import_corpus("yarn", "yarn/lantern.yarn", scoped_options);
	CHECK(source_of(scoped).contains("set Vars.coins -= 3"));
	CHECK(!source_of(scoped).contains("set coins -= 3"));
}

TEST_CASE("[Dialogue][Import] a converted Yarn script plays: the options, a variable the script set, and a node with a `when`") {
	const Dictionary result = import_corpus("yarn", "yarn/lantern.yarn");
	const Ref<DialogueResource> res = result_of(result);
	Dictionary context;
	context["coins"] = 5;
	context["name"] = "Sven";
	Play p;
	CHECK(p.runner->start(res, "Start", context) == OK);
	CHECK(p.plain() == "The lantern is failing.");
	CHECK(p.runner->get_line_id() == "mar-0001");
	p.runner->advance();
	CHECK(p.plain() == "Will you carry it?");
	CHECK(p.runner->get_tags()["mood"] == "hopeful");
	p.runner->advance();
	REQUIRE(p.runner->get_choices().size() == 3);
	CHECK(TestDialogue::choice_texts(p.runner) == Vector<String>({ "I will.", "I can buy oil.", "Not today." }));
	CHECK(p.runner->choose(0));
	CHECK(p.plain() == "Then take it, Sven.");
	// `-> Carried` needs `lantern == "carried"`, which the option's `set` made true.
	p.runner->advance();
	CHECK(p.plain() == "You carried it.");
	// Without the `set` the node does not start.
	Play fresh;
	CHECK(fresh.runner->start(res, "Carried", context) == ERR_UNAVAILABLE);
}

// ---------------------------------------------------------------------------------------------------------------------------
// Ink

TEST_CASE("[Dialogue][Import] an Ink story: knots, stitches, choices, nested choices, gathers, diverts, tunnels, variables and what has no equivalent") {
	const Dictionary result = import_corpus("ink", "ink/lantern.ink");
	check_promises(result);
	const Ref<DialogueResource> res = result_of(result);
	const String text = source_of(result);
	// A stitch is `knot_stitch`; a labelled gather at the top of a knot is a node of its own, so a divert to it works.
	CHECK(res->get_node_names() == PackedStringArray({ "start", "keeper", "keeper_top", "keeper_carry", "stairs", "stairs_top" }));
	CHECK(text.contains("    set coins = 3\n    set lantern = \"none\""));
	// `*` once only, `+` sticky; `[...]` is only on the choice, what follows it is said after; `{cond}` is `[if]`.
	CHECK(text.contains("- I will.  [once]"));
	CHECK(text.contains("player: I will, I say."));
	CHECK(text.contains("- Buy oil  [once] [if coins >= 3]"));
	CHECK(text.contains("- Not today  #id:"));
	CHECK(!text.contains("- Not today  [once]"));
	CHECK(text.contains("- [fallback]"));
	// Nested choices (`**`) are choices in the body of the one above.
	CHECK(text.contains("        - Ask for more  [once]"));
	CHECK(text.contains("-> keeper_top"));
	CHECK(text.contains("-> stairs_top"));
	CHECK(text.contains("-> keeper_carry"));
	CHECK(text.contains("call stairs"));
	CHECK(text.contains("set steps += 1"));
	// A knot's name in an expression is its visit count; `{keeper}` in a line too.
	CHECK(text.contains("if seen(\"keeper\") > 1 {"));
	CHECK(text.contains("{seen(\"keeper\")} times"));
	// A knot with only stitches begins with the first.
	CHECK(text.contains("node stairs {\n    -> stairs_top\n}"));
	// Tags.
	CHECK(text.contains("#tired"));
	// The report.
	CHECK(items_with(result, "ink.function").size() == 1);
	CHECK(items_with(result, "ink.sequence").size() == 1);
	CHECK(items_with(result, "ink.var").size() == 1);
	CHECK(Dictionary(items_with(result, "ink.sequence")[0])["severity"] == "warning");
	// Control: without `speaker_lines` the line `Marra: ...` is the narrator's.
	Dictionary options;
	options["speaker_lines"] = false;
	CHECK(source_of(import_corpus("ink", "ink/lantern.ink", options)).contains("narrator: Marra: The lantern is failing."));
}

TEST_CASE("[Dialogue][Import] a converted Ink story plays: the variables it sets, a choice the condition hides, and the divert after a choice") {
	const Dictionary result = import_corpus("ink", "ink/lantern.ink");
	const Ref<DialogueResource> res = result_of(result);
	Play p;
	CHECK(p.runner->start(res, "start") == OK);
	CHECK(p.plain() == "The lantern is failing.");
	p.runner->advance();
	CHECK(p.plain() == "It is cold up here.");
	p.runner->advance();
	CHECK(p.plain() == "Will you carry it?");
	p.runner->advance();
	REQUIRE(p.runner->get_choices().size() == 3);
	CHECK(TestDialogue::choice_texts(p.runner) == Vector<String>({ "I will.", "Buy oil", "Not today" }));
	CHECK(p.runner->choose(0));
	CHECK(p.plain() == "I will, I say.");
	p.runner->advance();
	CHECK(p.plain() == "Then take it.");
	// Starting at `keeper` without the story's `VAR`s: `coins` is nothing, so the oil choice is hidden.
	CHECK(p.runner->start(res, "keeper") == OK);
	p.runner->advance();
	CHECK(p.runner->get_choices().size() == 2);
}

// ---------------------------------------------------------------------------------------------------------------------------
// articy:draft

TEST_CASE("[Dialogue][Import] an articy:draft export: object IDs are line IDs, a fragment with a menu text is a choice, a condition is a gate, an instruction is `set`") {
	const Dictionary result = import_corpus("articy", "articy/lantern.json");
	check_promises(result);
	const Ref<DialogueResource> res = result_of(result);
	const String text = source_of(result);
	// The dialogue is a node, a merge (the hub) is one, and what a jump goes to is one; a jump itself is written where it is reached.
	CHECK(res->get_node_names() == PackedStringArray({ "Lantern_Dlg", "Lantern_Dlg_n000200", "Join" }));
	CHECK(res->get_line_ids().has("0x0100000000000200"));
	CHECK(res->get_line_ids().has("0x0100000000000300"));
	CHECK(res->get_line_ids().has("0x0100000000000300_menu"));
	CHECK(text.contains("- I will.  #id:0x0100000000000300_menu {\n        marra: Then take it.  #id:0x0100000000000300\n        -> Join"));
	// The condition in front of an option is the option's `[if]`.
	CHECK(text.contains("- I can buy oil.  [if Quest.coins >= 3 && Quest.lantern != \"carried\"]"));
	CHECK(text.contains("set Quest.coins -= 3"));
	CHECK(text.contains("set Quest.lantern = \"fuelled\""));
	CHECK(text.contains("do Game.ping(1)"));
	// Speakers: the entity's name and colour. Stage directions are a comment, BBCode comes from the markup.
	CHECK(Dictionary(res->get_speakers()["marra"])["color"] == "#e6b34d");
	CHECK(text.contains("// Stage directions: She holds it up."));
	CHECK(text.contains("Mind the [b]wick[/b].[br]Really."));
	// The variables' starting values are a note.
	CHECK(items_with(result, "articy.variables").size() == 1);
	CHECK(String(Dictionary(items_with(result, "articy.variables")[0])["what"]).contains("Quest.coins = 3"));
	// It plays: the first fragment, three options (one gated), and a loop back.
	Ref<TestDialogue::TestBag> quest = bag();
	quest->values["coins"] = 5;
	Dictionary context;
	context["Quest"] = quest;
	Play p;
	CHECK(p.runner->start(res, "Lantern_Dlg", context) == OK);
	CHECK(p.plain() == "The lantern is failing.");
	p.runner->advance();
	REQUIRE(p.runner->get_choices().size() == 3);
	CHECK(p.runner->choose(1));
	CHECK(p.plain() == "Good.");
	p.runner->advance();
	CHECK(quest->values["coins"] == Variant(2));
	CHECK(quest->values["lantern"] == "fuelled");
	CHECK(p.plain() == "Mind the wick.Really.");
	// With too few coins the gated option is hidden.
	quest->values["coins"] = 1;
	CHECK(p.runner->start(res, "Lantern_Dlg", context) == OK);
	p.runner->advance();
	CHECK(p.runner->get_choices().size() == 2);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The entry points

TEST_CASE("[Dialogue][Import] a wrong format, source that is not JSON and a missing file are errors in the report, not a crash") {
	Dictionary r = DialogueImporter::convert("twine", "");
	CHECK(!bool(r["ok"]));
	CHECK(items_with(r, "import.format").size() == 1);
	r = DialogueImporter::convert("articy", "this is not json");
	CHECK(!bool(r["ok"]));
	CHECK(items_with(r, "articy.json").size() == 1);
	CHECK(Dictionary(items_with(r, "articy.json")[0])["severity"] == "error");
	r = DialogueImporter::convert("articy", "{\"Settings\": {}}");
	CHECK(!bool(r["ok"]));
	CHECK(items_with(r, "articy.no_packages").size() == 1);
	r = DialogueImporter::convert_file("yarn", "modules/dialogue/examples/import/yarn/no_such_file.yarn");
	CHECK(!bool(r["ok"]));
	CHECK(items_with(r, "import.read").size() == 1);
	CHECK(DialogueImporter::get_formats() == PackedStringArray({ "dialogic", "yarn", "ink", "articy" }));
	CHECK(DialogueImporter::get_format_for_path("a/b.dtl") == "dialogic");
	CHECK(DialogueImporter::get_format_for_path("b.YARN") == "yarn");
	CHECK(DialogueImporter::get_format_for_path("b.talk") == "");
}

TEST_CASE("[Dialogue][Import] convert_file writes the .talk, a folder converts every file in it, and the command line says what it did") {
	const String dir = TestUtils::get_temp_path("dlg_import_" + itos(OS::get_singleton()->get_ticks_usec()));
	DirAccess::make_dir_recursive_absolute(dir);
	const String out = dir.path_join("lantern.talk");
	Dictionary r = DialogueImporter::convert_file("yarn", "modules/dialogue/examples/import/yarn/lantern.yarn", out);
	CHECK(bool(r["ok"]));
	CHECK(PackedStringArray(r["written"]) == PackedStringArray({ out }));
	REQUIRE(FileAccess::exists(out));
	CHECK(FileAccess::get_file_as_string(out).contains("#id:mar-0001"));
	// A folder of timelines: one .talk for each, named after it.
	r = DialogueImporter::convert_file("dialogic", "modules/dialogue/examples/import/dialogic", dir.path_join("all"));
	CHECK(bool(r["ok"]));
	CHECK(PackedStringArray(r["written"]).size() == 5);
	CHECK(FileAccess::exists(dir.path_join("all").path_join("seagull_a.talk")));
	// The command line.
	List<String> args;
	args.push_back("--headless");
	args.push_back("--dialogue-import");
	args.push_back("ink");
	args.push_back("modules/dialogue/examples/import/ink/lantern.ink");
	args.push_back(dir.path_join("ink.talk"));
	CHECK(DialogueImporter::run(args) == 0);
	CHECK(FileAccess::exists(dir.path_join("ink.talk")));
	// --strict makes a warning fail the run; a wrong command line fails too.
	args.push_back("--strict");
	CHECK(DialogueImporter::run(args) == 1);
	List<String> wrong;
	wrong.push_back("--dialogue-import");
	wrong.push_back("yarn");
	CHECK(DialogueImporter::run(wrong) == 1);
	// An error leaves no file behind: this is not Yarn.
	const String bad = dir.path_join("bad.json");
	Ref<FileAccess> f = FileAccess::open(bad, FileAccess::WRITE);
	f->store_string("[1, 2");
	f.unref();
	r = DialogueImporter::convert_file("articy", bad, dir.path_join("bad.talk"));
	CHECK(!bool(r["ok"]));
	CHECK(!FileAccess::exists(dir.path_join("bad.talk")));
}

TEST_CASE("[Dialogue][Import] text that ends like a tag or a modifier is reported, because the reader would take it for one") {
	const Dictionary r = DialogueImporter::convert("yarn", "title: A\n---\nMarra: I love C #\nMarra: Cue the [once]\nMarra: Fine.\n===\n");
	CHECK(items_with(r, "import.text_changed").size() >= 1);
}

} // namespace TestDialogueImport
