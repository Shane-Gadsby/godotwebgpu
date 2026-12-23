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

#include "modules/dialogue/dialogue_resource.h"
#include "modules/dialogue/dialogue_runner.h"
#include "modules/dialogue/tests/test_dialogue.h"


// Phase 5 of the dialogue system, the review tools: the choice analytics signal (task 765). (The fuzzer and the story diff add their
// own tests to this file.)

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

} // namespace TestDialogueReview
