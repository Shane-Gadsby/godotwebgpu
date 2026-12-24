/**************************************************************************/
/*  test_dialogue_review.h                                                */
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

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/dialogue/dialogue_check.h"
#include "modules/dialogue/dialogue_diff.h"
#include "modules/dialogue/dialogue_fuzz.h"
#include "modules/dialogue/dialogue_resource.h"
#include "modules/dialogue/dialogue_runner.h"
#include "modules/dialogue/tests/test_dialogue.h"

#ifdef TOOLS_ENABLED
#include "scene/gui/graph_node.h"

#include "modules/dialogue/editor/dialogue_graph_view.h"
#endif

// Phase 5 of the dialogue system, the review tools: the choice analytics signal (task 765), the playthrough fuzzer and its coverage
// (task 762) and the story diff (task 767). Each positive test has a control, a file or an edit that must not be reported.

namespace TestDialogueReview {

using namespace DialogueTalk;

static int line_of(const String &p_text, const String &p_needle) {
	const Vector<String> lines = p_text.split("\n");
	for (int i = 0; i < lines.size(); i++) {
		if (lines[i].contains(p_needle)) {
			return i + 1;
		}
	}
	return -1;
}

static const DialogueFuzzer::Finding *find_code(const Ref<DialogueFuzzer> &p_fuzzer, const String &p_code, int p_line = -1) {
	for (const DialogueFuzzer::Finding &f : p_fuzzer->get_finding_list()) {
		if (f.code == p_code && (p_line < 0 || f.line == p_line)) {
			return &f;
		}
	}
	return nullptr;
}

static int count_findings(const Ref<DialogueFuzzer> &p_fuzzer, const String &p_severity) {
	int n = 0;
	for (const DialogueFuzzer::Finding &f : p_fuzzer->get_finding_list()) {
		n += f.severity == p_severity ? 1 : 0;
	}
	return n;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Choice analytics (task 765)

class AnalyticsSink : public Object {
	GDCLASS(AnalyticsSink, Object);

public:
	Vector<Dictionary> events;
	Vector<String> order;
	void on_event(const Dictionary &p_event) {
		events.push_back(p_event);
		order.push_back("analytics");
	}
	void on_made(const Dictionary &p_choice) { order.push_back("made"); }
};

static const char *ANALYTICS_TALK =
		"speaker m \"Marra\"\n"
		"node start {\n"
		"    m: Hello.  #id:t-0001\n"
		"    - Yes.  #id:t-0002 {\n"
		"        m: Good.  #id:t-0003\n"
		"    }\n"
		"    - No.  [if Quest.open] [locked \"Closed\"]  #id:t-0004 {\n"
		"        -> END\n"
		"    }\n"
		"    - Maybe.  #id:t-0005 {\n"
		"        -> END\n"
		"    }\n"
		"}\n";

TEST_CASE("[Dialogue][Analytics] choice_analytics carries what a sink needs, and only the variables the project opts into") {
	TestDialogue::register_test_classes();
	Ref<DialogueResource> res = TestDialogue::from_text(String(ANALYTICS_TALK), "res://dialogue/analytics.talk");
	Dictionary context;
	context["Quest"] = TestDialogue::bag();

	DialogueRunner *runner = memnew(DialogueRunner);
	AnalyticsSink *sink = memnew(AnalyticsSink);
	runner->connect("choice_made", callable_mp(sink, &AnalyticsSink::on_made));
	runner->connect("choice_analytics", callable_mp(sink, &AnalyticsSink::on_event));
	runner->set_variables(Dictionary({ { "coins", 5 }, { "secret", "do not share" } }));
	PackedStringArray names;
	names.push_back("coins");
	names.push_back("Quest.open");
	names.push_back("nobody");
	runner->set_analytics_variables(names);

	REQUIRE(runner->start(res, "start", context) == OK);
	REQUIRE(runner->get_state_id() == DialogueRunner::STATE_LINE);
	runner->advance();
	REQUIRE(runner->has_choices());
	// The locked one cannot be chosen and says nothing.
	CHECK_FALSE(runner->choose(1));
	CHECK(sink->events.size() == 0);
	OS::get_singleton()->delay_usec(20000);
	CHECK(runner->choose(0));
	REQUIRE(sink->events.size() == 1);
	const Dictionary e = sink->events[0];
	CHECK(String(e["conversation"]) == "res://dialogue/analytics.talk");
	CHECK(String(e["start_node"]) == "start");
	CHECK(String(e["file"]) == "res://dialogue/analytics.talk");
	CHECK(String(e["node"]) == "start");
	CHECK(String(e["line_id"]) == "t-0001");
	CHECK(int(e["choice_index"]) == 0);
	CHECK(String(e["choice_id"]) == "t-0002");
	CHECK(String(e["choice_text"]) == "Yes.");
	CHECK(int(e["sequence"]) == 0);
	CHECK(int(e["line"]) == line_of(String(ANALYTICS_TALK), "Yes."));
	CHECK(int(e["options_shown"]) == 3);
	CHECK(int(e["options_locked"]) == 1);
	const Array options = e["options"];
	REQUIRE(options.size() == 3);
	CHECK(String(Dictionary(options[1])["id"]) == "t-0004");
	CHECK(bool(Dictionary(options[1])["locked"]));
	CHECK_FALSE(bool(Dictionary(options[0])["locked"]));
	CHECK(double(e["time_to_choose"]) >= 0.015);
	// Only what the project named, and what it named comes with its value (nothing for a name nobody has).
	const Dictionary vars = e["variables"];
	CHECK(vars.size() == 3);
	CHECK(int(vars["coins"]) == 5);
	CHECK(vars.has("Quest.open"));
	CHECK(vars["Quest.open"].get_type() == Variant::NIL);
	CHECK_FALSE(vars.has("secret"));
	// The choice was announced first, then analysed.
	REQUIRE(sink->order.size() == 2);
	CHECK(sink->order[0] == "made");
	CHECK(sink->order[1] == "analytics");

	memdelete(sink);
	memdelete(runner);
}

TEST_CASE("[Dialogue][Analytics] a game that names no variables shares none, and the project setting is the default") {
	Ref<DialogueResource> res = TestDialogue::from_text(String(ANALYTICS_TALK), "res://dialogue/analytics.talk");
	Dictionary context;
	context["Quest"] = TestDialogue::bag();
	{
		DialogueRunner *runner = memnew(DialogueRunner);
		AnalyticsSink *sink = memnew(AnalyticsSink);
		runner->connect("choice_analytics", callable_mp(sink, &AnalyticsSink::on_event));
		runner->set_variables(Dictionary({ { "coins", 5 } }));
		REQUIRE(runner->start(res, "start", context) == OK);
		runner->advance();
		CHECK(runner->choose(2));
		REQUIRE(sink->events.size() == 1);
		CHECK(Dictionary(sink->events[0]["variables"]).is_empty());
		CHECK(int(sink->events[0]["choice_index"]) == 2);
		CHECK(String(sink->events[0]["choice_id"]) == "t-0005");
		memdelete(sink);
		memdelete(runner);
	}
	REQUIRE(ProjectSettings::get_singleton()->has_setting("dialogue/analytics/variables"));
	PackedStringArray opted;
	opted.push_back("coins");
	ProjectSettings::get_singleton()->set_setting("dialogue/analytics/variables", opted);
	{
		DialogueRunner *runner = memnew(DialogueRunner);
		AnalyticsSink *sink = memnew(AnalyticsSink);
		runner->connect("choice_analytics", callable_mp(sink, &AnalyticsSink::on_event));
		runner->set_variables(Dictionary({ { "coins", 5 } }));
		REQUIRE(runner->start(res, "start", context) == OK);
		runner->advance();
		CHECK(runner->choose(0));
		REQUIRE(sink->events.size() == 1);
		CHECK(int(Dictionary(sink->events[0]["variables"])["coins"]) == 5);
		memdelete(sink);
		memdelete(runner);
	}
	ProjectSettings::get_singleton()->set_setting("dialogue/analytics/variables", PackedStringArray());
}

// ---------------------------------------------------------------------------------------------------------------------------
// The fuzzer and coverage (task 762)

static const char *FLAWED_TALK =
		"speaker m \"Marra\"\n"
		"node start {\n"
		"    m: Welcome.  #id:f-0001\n"
		"    if Quest.done and not Quest.done {\n"
		"        m: Impossible.  #id:f-0002\n"
		"    }\n"
		"    - Go on.  #id:f-0003 {\n"
		"        -> next\n"
		"    }\n"
		"    - Secret.  [if Quest.done and not Quest.done]  #id:f-0004 {\n"
		"        m: Hidden.  #id:f-0005\n"
		"    }\n"
		"}\n"
		"node next {\n"
		"    m: Here.  #id:f-0006\n"
		"    m: Oops {nonexistent_function(1)}  #id:f-0007\n"
		"    -> gated\n"
		"}\n"
		"node gated when Quest.done and not Quest.done {\n"
		"    m: Never.  #id:f-0008\n"
		"}\n"
		"node orphan {\n"
		"    m: Nobody comes.  #id:f-0009\n"
		"}\n";

static const char *CLEAN_TALK =
		"speaker m \"Marra\"\n"
		"node start {\n"
		"    m: Hello.  #id:c-0001\n"
		"    - Ask.  #id:c-0002 {\n"
		"        m: Answer.  #id:c-0003\n"
		"    }\n"
		"    - Leave.  #id:c-0004 {\n"
		"        -> END\n"
		"    }\n"
		"}\n";

static Ref<DialogueFuzzer> fuzz_text(const String &p_text, const String &p_path, int p_runs = 60, int64_t p_seed = 1) {
	Ref<DialogueResource> res = TestDialogue::from_text(p_text, p_path);
	Ref<DialogueFuzzer> fuzzer;
	fuzzer.instantiate();
	fuzzer->set_runs(p_runs);
	fuzzer->set_seed(p_seed);
	Array list;
	list.push_back(res);
	fuzzer->fuzz(list);
	return fuzzer;
}

TEST_CASE("[Dialogue][Fuzzer] comments after code change no finding, and its lines and columns stay where the statements are") {
	const String plain = String(FLAWED_TALK);
	String commented = plain.replace("-> gated\n", "-> gated // a comment\n").replace("if Quest.done and not Quest.done {", "if Quest.done and not Quest.done { // never");
	CHECK(commented != plain);
	const Ref<DialogueFuzzer> a = fuzz_text(plain, "res://dialogue/flawed.talk");
	const Ref<DialogueFuzzer> b = fuzz_text(commented, "res://dialogue/flawed.talk");
	REQUIRE(a->get_finding_list().size() > 0);
	REQUIRE(a->get_finding_list().size() == b->get_finding_list().size());
	for (int i = 0; i < a->get_finding_list().size(); i++) {
		const DialogueFuzzer::Finding &x = a->get_finding_list()[i];
		const DialogueFuzzer::Finding &y = b->get_finding_list()[i];
		CHECK(x.code == y.code);
		CHECK(x.line == y.line);
		CHECK(x.column == y.column);
		CHECK(x.count == y.count);
	}
	CHECK(find_code(b, "condition.never_true", line_of(commented, "if Quest.done and not Quest.done {")) != nullptr);
}

TEST_CASE("[Dialogue][Fuzzer] it finds the unreachable line and choice, the condition that is never true, a dead end and a runtime error, each where it is") {
	const String text = String(FLAWED_TALK);
	const Ref<DialogueFuzzer> f = fuzz_text(text, "res://dialogue/flawed.talk");

	// A condition that is never true, and what hangs on it says so once, at the condition.
	const int if_line = line_of(text, "if Quest.done and not Quest.done {");
	const DialogueFuzzer::Finding *never = find_code(f, "condition.never_true", if_line);
	REQUIRE(never != nullptr);
	CHECK(never->severity == "warning");
	CHECK(never->column == 5);
	CHECK(never->file == "res://dialogue/flawed.talk");
	CHECK(find_code(f, "line.unreached", line_of(text, "Impossible")) == nullptr);
	// The choice behind its own never-true condition, and the node behind a guard that never passes.
	CHECK(find_code(f, "condition.never_true", line_of(text, "Secret.")) != nullptr);
	CHECK(find_code(f, "condition.never_true", line_of(text, "node gated")) != nullptr);
	// A jump to a node every guard of which fails.
	const DialogueFuzzer::Finding *dead = find_code(f, "dead_end", line_of(text, "-> gated"));
	REQUIRE(dead != nullptr);
	CHECK(dead->count == 60);
	// A node nothing leads to.
	const DialogueFuzzer::Finding *orphan = find_code(f, "node.unreached", line_of(text, "node orphan"));
	REQUIRE(orphan != nullptr);
	// A mistake at run time, with the file, line and column, and the conversation went on (the next line was said).
	const DialogueFuzzer::Finding *err = find_code(f, "runtime.error", line_of(text, "Oops"));
	REQUIRE(err != nullptr);
	CHECK(err->severity == "error");
	CHECK(err->column == 5);
	CHECK(err->message.contains("nonexistent_function"));
	const String report = f->get_text();
	CHECK(report.contains("res://dialogue/flawed.talk:" + itos(line_of(text, "Oops")) + ":5: error:"));
	// The coverage knows what was said: Welcome every run, Impossible never.
	const Dictionary cov = Dictionary(f->get_coverage())["res://dialogue/flawed.talk"];
	const Dictionary lines = cov["lines"];
	CHECK(int(lines[line_of(text, "Welcome.")]) == 60);
	CHECK(int(lines[line_of(text, "Impossible")]) == 0);
	CHECK(int(lines[line_of(text, "Oops")]) == 60);
	CHECK(int(cov["lines_reached"]) < int(cov["lines_total"]));
	const Dictionary nodes = cov["nodes"];
	CHECK(int(Dictionary(nodes["orphan"])["entered"]) == 0);
	CHECK(int(Dictionary(nodes["start"])["entered"]) == 60);
}

TEST_CASE("[Dialogue][Fuzzer] a conversation with nothing wrong in it has nothing reported, and the fuzzer leaves the resource alone") {
	Ref<DialogueResource> res = TestDialogue::from_text(String(CLEAN_TALK), "res://dialogue/clean.talk");
	const String before = res->get_source();
	Ref<DialogueFuzzer> f;
	f.instantiate();
	f->set_runs(80);
	Array list;
	list.push_back(res);
	const Dictionary report = f->fuzz(list);
	CHECK(f->get_finding_list().size() == 0);
	CHECK(int(report["runs"]) == 80);
	const Dictionary file = Array(report["files"])[0];
	CHECK(int(file["lines_reached"]) == int(file["lines_total"]));
	CHECK(int(file["choices_taken"]) == int(file["choices_total"]));
	CHECK(res->get_source() == before);
}

TEST_CASE("[Dialogue][Fuzzer] values the file tests a variable against are tried, so a condition on one exact number is reached; one that cannot be true is found") {
	const String text = String(
			"speaker m \"M\"\n"
			"node start {\n"
			"    m: Hi.  #id:b-0001\n"
			"    if Player.coins == 7 {\n"
			"        m: Seven.  #id:b-0002\n"
			"    }\n"
			"    if Player.coins >= 3 {\n"
			"        m: Rich.  #id:b-0003\n"
			"    } else {\n"
			"        m: Poor.  #id:b-0004\n"
			"    }\n"
			"    if Player.coins == 7 and Player.coins == 8 {\n"
			"        m: Both.  #id:b-0005\n"
			"    }\n"
			"}\n");
	const Ref<DialogueFuzzer> f = fuzz_text(text, "res://dialogue/boundary.talk", 200);
	CHECK(find_code(f, "line.unreached", line_of(text, "Seven.")) == nullptr);
	CHECK(find_code(f, "line.unreached", line_of(text, "Rich.")) == nullptr);
	CHECK(find_code(f, "line.unreached", line_of(text, "Poor.")) == nullptr);
	CHECK(find_code(f, "condition.never_true", line_of(text, "Player.coins >= 3")) == nullptr);
	CHECK(find_code(f, "condition.never_false", line_of(text, "Player.coins >= 3")) == nullptr);
	CHECK(find_code(f, "condition.never_true", line_of(text, "Player.coins == 7 and")) != nullptr);
	// No error from comparing a number with nothing: the made-up values are numbers where the file does arithmetic with them.
	CHECK(count_findings(f, "error") == 0);
}

TEST_CASE("[Dialogue][Fuzzer] a loop with no way out is found, and a choice that can be taken only once leaves a dead end") {
	const String loop = String(
			"speaker m \"M\"\n"
			"node start {\n"
			"    m: Again.  #id:l-0001\n"
			"    - Once more.  #id:l-0002 {\n"
			"        -> start\n"
			"    }\n"
			"}\n");
	Ref<DialogueResource> res = TestDialogue::from_text(loop, "res://dialogue/loop.talk");
	Ref<DialogueFuzzer> f;
	f.instantiate();
	f->set_runs(3);
	f->set_max_steps(50);
	Array list;
	list.push_back(res);
	f->fuzz(list);
	const DialogueFuzzer::Finding *stuck = find_code(f, "loop.no_exit");
	REQUIRE(stuck != nullptr);
	CHECK((stuck->line == line_of(loop, "Again.") || stuck->line == line_of(loop, "Once more.")));
	CHECK(stuck->message.contains("50 steps"));

	// A control: a conversation that ends is not a loop.
	const Ref<DialogueFuzzer> ends = fuzz_text(String(CLEAN_TALK), "res://dialogue/clean.talk", 20);
	CHECK(find_code(ends, "loop.no_exit") == nullptr);

	const String once = String(
			"speaker m \"M\"\n"
			"node start {\n"
			"    m: Hi.  #id:d-0001\n"
			"    - Only once.  [once]  #id:d-0002 {\n"
			"        -> start\n"
			"    }\n"
			"}\n");
	const Ref<DialogueFuzzer> o = fuzz_text(once, "res://dialogue/once.talk", 5);
	const DialogueFuzzer::Finding *none = find_code(o, "choices.none_available", line_of(once, "Only once."));
	REQUIRE(none != nullptr);
	CHECK(none->count == 5);
}

TEST_CASE("[Dialogue][Fuzzer] the same seed gives the same report, entry points can be named, and a file with syntax errors is skipped") {
	const String text = String(FLAWED_TALK);
	const Ref<DialogueFuzzer> a = fuzz_text(text, "res://dialogue/flawed.talk", 40, 5);
	const Ref<DialogueFuzzer> b = fuzz_text(text, "res://dialogue/flawed.talk", 40, 5);
	CHECK(a->get_text() == b->get_text());
	CHECK(a->get_finding_list().size() == b->get_finding_list().size());
	CHECK(int(a->get_report()["steps"]) == int(b->get_report()["steps"]));

	// Starting at `next` only: `start` is the node nobody entered.
	Ref<DialogueResource> res = TestDialogue::from_text(text, "res://dialogue/flawed.talk");
	Ref<DialogueFuzzer> f;
	f.instantiate();
	f->set_runs(10);
	PackedStringArray entries;
	entries.push_back("next");
	f->set_entries(entries);
	Array list;
	list.push_back(res);
	f->fuzz(list);
	CHECK(find_code(f, "node.unreached", line_of(text, "node start")) != nullptr);
	CHECK(find_code(f, "node.unreached", line_of(text, "node next")) == nullptr);
	CHECK(int(Dictionary(Dictionary(f->get_coverage())["res://dialogue/flawed.talk"])["lines_reached"]) >= 2);

	const Ref<DialogueFuzzer> broken = fuzz_text("node start {\n    m: Hi.\n", "res://dialogue/broken.talk", 5);
	const DialogueFuzzer::Finding *skipped = find_code(broken, "fuzz.skipped");
	REQUIRE(skipped != nullptr);
	CHECK(skipped->severity == "info");
}

TEST_CASE("[Dialogue][Fuzzer] --dialogue-check --fuzz reports the same findings, in the checker's form, and exit code 1 for a runtime error") {
	const String dir = TestUtils::get_temp_path("dialogue_fuzz");
	DirAccess::make_dir_recursive_absolute(dir);
	const String flawed = dir.path_join("flawed.talk");
	const String clean = dir.path_join("clean.talk");
	{
		Ref<FileAccess> f = FileAccess::open(flawed, FileAccess::WRITE);
		f->store_string(String(FLAWED_TALK));
		f = FileAccess::open(clean, FileAccess::WRITE);
		f->store_string(String(CLEAN_TALK));
	}
	DialogueCheck::Options options;
	options.paths.push_back(dir);
	options.fuzz_runs = 30;
	int files = 0;
	Dictionary report;
	const Vector<DialogueCheck::Problem> problems = DialogueCheck::check(options, &files, nullptr, &report);
	CHECK(files == 2);
	bool dead_end = false;
	bool runtime = false;
	for (const DialogueCheck::Problem &p : problems) {
		if (p.code == "dead_end" && p.file == flawed && p.line == line_of(String(FLAWED_TALK), "-> gated")) {
			dead_end = true;
		}
		if (p.code == "runtime.error" && p.file == flawed) {
			runtime = true;
			CHECK(p.severity == "error");
		}
		CHECK_FALSE((p.file == clean && p.severity != "info"));
	}
	CHECK(dead_end);
	CHECK(runtime);
	CHECK(Array(report["files"]).size() == 2);
	const String json = DialogueCheck::format_json(problems, files, report);
	Variant parsed = JSON::parse_string(json);
	REQUIRE(parsed.get_type() == Variant::DICTIONARY);
	CHECK(Dictionary(parsed).has("fuzz"));
	CHECK(DialogueCheck::format_fuzz_summary(report).contains("lines reached"));

	List<String> args;
	args.push_back("--dialogue-check");
	args.push_back(flawed);
	args.push_back("--fuzz");
	args.push_back("20");
	CHECK(DialogueCheck::run(args) == 1);
	List<String> ok;
	ok.push_back("--dialogue-check");
	ok.push_back(clean);
	ok.push_back("--fuzz");
	ok.push_back("20");
	CHECK(DialogueCheck::run(ok) == 0);
	// Without --fuzz the flawed file is a clean bill for the checker: the runtime error is the fuzzer's find.
	List<String> plain;
	plain.push_back("--dialogue-check");
	plain.push_back(flawed);
	CHECK(DialogueCheck::run(plain) == 0);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][Dialogue][EditorTools][Graph][Fuzzer] the graph shows how much of each node was said, and clears when the coverage does") {
	const String text = String(FLAWED_TALK);
	const Ref<DialogueFuzzer> f = fuzz_text(text, "res://dialogue/flawed.talk");
	Ref<DialogueResource> res = TestDialogue::from_text(text, "res://dialogue/flawed.talk");
	DialogueGraphView *view = memnew(DialogueGraphView);
	view->set_size(Size2(1200, 800));
	view->set_resource(res);
	REQUIRE(view->get_graph_node("orphan") != nullptr);
	const String plain_start = view->get_graph_node("start")->get_title();
	CHECK_FALSE(plain_start.contains("%"));
	CHECK_FALSE(view->has_coverage());

	view->set_coverage(Dictionary(f->get_coverage())["res://dialogue/flawed.talk"]);
	CHECK(view->has_coverage());
	CHECK(view->get_graph_node("orphan")->get_title().contains("0%"));
	CHECK(view->get_graph_node("start")->get_title().contains("%"));
	CHECK(view->get_graph_node("next")->get_title().contains("100%"));

	view->set_coverage(Dictionary());
	CHECK_FALSE(view->has_coverage());
	CHECK(view->get_graph_node("orphan")->get_title() == "orphan");
	memdelete(view);
}
#endif // TOOLS_ENABLED

// ---------------------------------------------------------------------------------------------------------------------------
// The story diff (task 767)

static const char *DIFF_BASE =
		"speaker m \"Marra\"\n"
		"speaker s \"Sven\" color:#ffffff\n"
		"\n"
		"node start {\n"
		"    m: Welcome.  #id:d-0001\n"
		"    - Take the lamp.  [if Quest.open]  #id:d-0002 {\n"
		"        set Quest.lamp = \"taken\"\n"
		"        cue camera close_up m\n"
		"        -> keeper\n"
		"    }\n"
		"    - Leave.  #id:d-0003 {\n"
		"        -> END\n"
		"    }\n"
		"}\n"
		"\n"
		"node keeper {\n"
		"    s: Careful.  #id:d-0004\n"
		"    m: It is late.  #id:d-0005\n"
		"}\n";

static Dictionary diff_of(const String &p_new) {
	return DialogueDiff::compare(String(DIFF_BASE), p_new, "before", "after");
}

static Array changes_of(const Dictionary &p_diff) {
	return p_diff["changes"];
}

static int summary(const Dictionary &p_diff, const String &p_key) {
	return int(Dictionary(p_diff["summary"])[p_key]);
}

TEST_CASE("[Dialogue][Diff] an edited line is one changed line, found by its ID") {
	const Dictionary d = diff_of(String(DIFF_BASE).replace("Welcome.", "Welcome back."));
	REQUIRE(changes_of(d).size() == 1);
	const Dictionary c = changes_of(d)[0];
	CHECK(String(c["kind"]) == "changed");
	CHECK(String(c["what"]) == "line");
	CHECK(String(c["id"]) == "d-0001");
	CHECK(String(c["node"]) == "start");
	CHECK(int(c["old_line"]) == 5);
	CHECK(int(c["new_line"]) == 5);
	const Array details = c["details"];
	REQUIRE(details.size() == 1);
	CHECK(String(details[0]) == "text: \"Welcome.\" -> \"Welcome back.\"");
	CHECK(summary(d, "changed") == 1);
	CHECK(summary(d, "added") + summary(d, "removed") + summary(d, "moved") == 0);
}

TEST_CASE("[Dialogue][Diff] comments, blank lines, node positions and a different order of nothing are not changes") {
	String edited = String(DIFF_BASE);
	edited = edited.replace("node start {\n", "// the first node\n\n\nnode start {\n    // a note to self\n");
	edited += "\n//@layout start 10 20\n//@layout keeper 300 40\n//@next-id 6\n";
	const Dictionary d = diff_of(edited);
	CHECK(bool(d["empty"]));
	CHECK(changes_of(d).size() == 0);
	CHECK(DialogueDiff::to_text(d).contains("No changes to the story"));
	// Control: the corpus against itself, and against what the writer makes of it.
	for (const String name : { "marra.talk", "keeper_hall.talk", "fog.talk", "sven.talk" }) {
		const String original = TestDialogue::corpus_text(name);
		Ref<DialogueResource> r = TestDialogue::from_text(original);
		CHECK(bool(DialogueDiff::compare(original, original)["empty"]));
		CHECK_MESSAGE(bool(DialogueDiff::compare(original, r->write())["empty"]), name);
	}
}

TEST_CASE("[Dialogue][Diff] a line that moved to another node is moved, not removed and added") {
	String edited = String(DIFF_BASE);
	edited = edited.replace("    m: It is late.  #id:d-0005\n", "");
	edited = edited.replace("    m: Welcome.  #id:d-0001\n", "    m: Welcome.  #id:d-0001\n    m: It is late.  #id:d-0005\n");
	const Dictionary d = diff_of(edited);
	REQUIRE(changes_of(d).size() == 1);
	const Dictionary c = changes_of(d)[0];
	CHECK(String(c["kind"]) == "moved");
	CHECK(String(c["id"]) == "d-0005");
	CHECK(String(c["node"]) == "start");
	CHECK(String(c["from_node"]) == "keeper");
	CHECK(summary(d, "moved") == 1);
	CHECK(summary(d, "added") == 0);
	CHECK(summary(d, "removed") == 0);
	CHECK(DialogueDiff::to_text(d).contains("moved from node `keeper`"));
}

TEST_CASE("[Dialogue][Diff] nodes added, removed and renamed (found by the lines inside)") {
	// Renamed, and the jump to it follows.
	const Dictionary renamed = diff_of(String(DIFF_BASE).replace("node keeper {", "node lamp_room {").replace("-> keeper", "-> lamp_room"));
	REQUIRE(changes_of(renamed).size() == 2);
	bool saw_node = false;
	bool saw_jump = false;
	for (int i = 0; i < changes_of(renamed).size(); i++) {
		const Dictionary c = changes_of(renamed)[i];
		if (String(c["what"]) == "node") {
			saw_node = true;
			CHECK(String(c["kind"]) == "changed");
			CHECK(String(c["node"]) == "lamp_room");
			CHECK(String(Array(c["details"])[0]) == "renamed from `keeper`");
		} else if (String(c["what"]) == "jump") {
			saw_jump = true;
			CHECK(String(c["kind"]) == "changed");
			CHECK(String(Array(c["details"])[0]) == "target: \"keeper\" -> \"lamp_room\"");
		}
	}
	CHECK(saw_node);
	CHECK(saw_jump);
	CHECK(summary(renamed, "added") + summary(renamed, "removed") == 0);

	// Removed: the node and each of its lines.
	const Dictionary gone = diff_of(String(DIFF_BASE).substr(0, String(DIFF_BASE).find("\nnode keeper {")));
	CHECK(summary(gone, "nodes_removed") == 1);
	CHECK(summary(gone, "removed") == 3);
	// Added: the node and its lines.
	const Dictionary extra = diff_of(String(DIFF_BASE) + "\nnode cellar {\n    m: Damp.  #id:d-0006\n}\n");
	CHECK(summary(extra, "nodes_added") == 1);
	CHECK(summary(extra, "added") == 2);
	const Array list = changes_of(extra);
	CHECK(String(Dictionary(list[0])["node"]) == "cellar");
	CHECK(String(Dictionary(list[1])["id"]) == "d-0006");
}

TEST_CASE("[Dialogue][Diff] choices, conditions, `set`, `cue` and jumps are compared by what they say") {
	// A choice added and one removed.
	String edited = String(DIFF_BASE);
	edited = edited.replace("    - Leave.  #id:d-0003 {\n        -> END\n    }\n", "    - Ask.  #id:d-0006 {\n        -> END\n    }\n");
	const Dictionary d1 = diff_of(edited);
	bool added = false;
	bool removed = false;
	for (int i = 0; i < changes_of(d1).size(); i++) {
		const Dictionary c = changes_of(d1)[i];
		if (String(c["what"]) == "choice" && String(c["kind"]) == "added" && String(c["id"]) == "d-0006") {
			added = true;
		}
		if (String(c["what"]) == "choice" && String(c["kind"]) == "removed" && String(c["id"]) == "d-0003") {
			removed = true;
		}
	}
	CHECK(added);
	CHECK(removed);

	// A condition.
	const Dictionary d2 = diff_of(String(DIFF_BASE).replace("[if Quest.open]", "[if Quest.open and Player.coins > 2]"));
	REQUIRE(changes_of(d2).size() == 1);
	CHECK(String(Dictionary(changes_of(d2)[0])["what"]) == "choice");
	CHECK(String(Dictionary(changes_of(d2)[0])["id"]) == "d-0002");
	CHECK(String(Array(Dictionary(changes_of(d2)[0])["details"])[0]) == "condition: \"Quest.open\" -> \"Quest.open and Player.coins > 2\"");

	// A value and a cue's arguments, inside a choice (so the change says where it is).
	const Dictionary d3 = diff_of(String(DIFF_BASE).replace("\"taken\"", "\"lit\"").replace("close_up m", "close_up s"));
	REQUIRE(changes_of(d3).size() == 2);
	for (int i = 0; i < changes_of(d3).size(); i++) {
		const Dictionary c = changes_of(d3)[i];
		CHECK(String(c["kind"]) == "changed");
		CHECK(String(c["context"]).begins_with("choice \"Take the lamp.\""));
	}
	CHECK(String(Dictionary(changes_of(d3)[0])["what"]) == "set");
	CHECK(String(Array(Dictionary(changes_of(d3)[0])["details"])[0]) == "value: \"\"taken\"\" -> \"\"lit\"\"");
	CHECK(String(Dictionary(changes_of(d3)[1])["what"]) == "cue");

	// A node's guard, and a speaker's name.
	const Dictionary d4 = diff_of(String(DIFF_BASE).replace("node keeper {", "node keeper when Quest.open {").replace("\"Marra\"", "\"Marra the keeper\""));
	CHECK(summary(d4, "changed") == 2);
	bool speaker = false;
	for (int i = 0; i < changes_of(d4).size(); i++) {
		const Dictionary c = changes_of(d4)[i];
		if (String(c["what"]) == "speaker") {
			speaker = true;
			CHECK(String(Array(c["details"])[0]) == "name: \"Marra\" -> \"Marra the keeper\"");
		}
	}
	CHECK(speaker);
}

TEST_CASE("[Dialogue][Diff] lines with no ID are paired when they are edited in place") {
	const String old_text = "speaker m \"M\"\nnode start {\n    m: Hello.\n    m: Goodbye.\n}\n";
	const Dictionary d = DialogueDiff::compare(old_text, old_text.replace("Hello.", "Hello there."));
	REQUIRE(changes_of(d).size() == 1);
	CHECK(String(Dictionary(changes_of(d)[0])["kind"]) == "changed");
	CHECK(String(Array(Dictionary(changes_of(d)[0])["details"])[0]) == "text: \"Hello.\" -> \"Hello there.\"");
	CHECK(summary(d, "added") + summary(d, "removed") == 0);
}

TEST_CASE("[Dialogue][Diff] text and HTML say it, and HTML is escaped") {
	const Dictionary d = diff_of(String(DIFF_BASE).replace("Welcome.", "Hi <script>alert(1)</script> & bye."));
	const String text = DialogueDiff::to_text(d);
	CHECK(text.contains("Story changes: before -> after"));
	CHECK(text.contains("~ line #d-0001 (line 5)"));
	CHECK(text.contains("text: \"Welcome.\" -> \"Hi <script>alert(1)</script> & bye.\""));
	const String html = DialogueDiff::to_html(d, "Review <me>");
	CHECK(html.begins_with("<!DOCTYPE html>"));
	CHECK(html.contains("&lt;script&gt;alert(1)&lt;/script&gt; &amp; bye."));
	CHECK_FALSE(html.contains("<script>"));
	CHECK(html.contains("<title>Review &lt;me&gt;</title>"));
	CHECK(html.contains("class=\"c changed\""));
	CHECK(DialogueDiff::change_title(Dictionary(changes_of(d)[0])).begins_with("~ line #d-0001"));
}

TEST_CASE("[Dialogue][Diff] --dialogue-diff compares two files and writes text, HTML or JSON where it is told") {
	const String dir = TestUtils::get_temp_path("dialogue_diff");
	DirAccess::make_dir_recursive_absolute(dir);
	const String old_path = dir.path_join("old.talk");
	const String new_path = dir.path_join("new.talk");
	const String out_path = dir.path_join("out.txt");
	{
		Ref<FileAccess> f = FileAccess::open(old_path, FileAccess::WRITE);
		f->store_string(String(DIFF_BASE));
		f = FileAccess::open(new_path, FileAccess::WRITE);
		f->store_string(String(DIFF_BASE).replace("Welcome.", "Welcome back."));
	}
	List<String> args;
	args.push_back("--dialogue-diff");
	args.push_back(old_path);
	args.push_back(new_path);
	args.push_back("--out");
	args.push_back(out_path);
	CHECK(DialogueCheck::run(args) == 0); // the same entry point serves both commands
	CHECK(FileAccess::get_file_as_string(out_path).contains("text: \"Welcome.\" -> \"Welcome back.\""));
	args.push_back("--html");
	CHECK(DialogueDiff::run(args) == 0);
	CHECK(FileAccess::get_file_as_string(out_path).begins_with("<!DOCTYPE html>"));
	List<String> json;
	json.push_back("--dialogue-diff");
	json.push_back(old_path);
	json.push_back(new_path);
	json.push_back("--json");
	json.push_back("--out");
	json.push_back(out_path);
	CHECK(DialogueDiff::run(json) == 0);
	Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(out_path));
	REQUIRE(parsed.get_type() == Variant::ARRAY);
	CHECK(Array(parsed).size() == 1);
	// A file that is not there is exit code 1.
	List<String> missing;
	missing.push_back("--dialogue-diff");
	missing.push_back(old_path);
	missing.push_back(dir.path_join("nope.talk"));
	CHECK(DialogueDiff::run(missing) == 1);
	List<String> one;
	one.push_back("--dialogue-diff");
	one.push_back(old_path);
	CHECK(DialogueDiff::run(one) == 1);
}

TEST_CASE("[Dialogue][Diff] a file is compared with its committed version, and with an empty one when it is new") {
	const String path = "modules/dialogue/examples/marra.talk";
	const String committed = DialogueDiff::compare_with_git(path, "HEAD", Variant()).get("error", "");
	if (!committed.is_empty()) {
		MESSAGE("git cannot answer here, so the committed-version comparison is skipped: ", committed);
		return;
	}
	const String text = FileAccess::get_file_as_string(path);
	// What is on disk is what was committed (the examples are not edited by a test run); an edit shows against it.
	const Dictionary same = DialogueDiff::compare_with_git(path, "HEAD", text);
	CHECK(bool(same["empty"]));
	const Dictionary edited = DialogueDiff::compare_with_git(path, "HEAD", text + "\nnode zzz_added_in_a_test {\n    marra: Hello.\n}\n");
	CHECK_FALSE(bool(edited["empty"]));
	CHECK(summary(edited, "nodes_added") == 1);
	CHECK(String(edited["old_name"]) == "marra.talk (HEAD)");
	// A file git has never seen: everything in it is new.
	const Dictionary d = DialogueDiff::compare_with_git("modules/dialogue/examples/not_committed_yet.talk", "HEAD", String(DIFF_BASE));
	CHECK(String(d.get("error", "")).is_empty());
	CHECK(summary(d, "nodes_added") == 2);
}

} // namespace TestDialogueReview
