/**************************************************************************/
/*  test_dialogue.h                                                       */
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

#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/variant/variant_utility.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/dialogue/dialogue_check.h"
#include "modules/dialogue/dialogue_resource.h"
#include "modules/dialogue/dialogue_runner.h"
#include "modules/dialogue/dialogue_tree.h"

#ifdef MODULE_HTML_UI_ENABLED
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"
#endif

// The dialogue system (modules/dialogue): the `.talk` parser and writer, the checker, the edit operations a graph editor uses, and
// the runner. The corpus is modules/dialogue/examples (the six conversations the syntax was chosen with, plus the cast files and
// shared.talk they point at), read from the working directory, which is the repository root for a `--test` run.

namespace TestDialogue {

using namespace DialogueTalk;

// A thing a conversation can read and write: any name is a property, so a test needs no script for `Quest.lantern` or `Player.coins`.
class TestBag : public RefCounted {
	GDCLASS(TestBag, RefCounted);

public:
	Dictionary values;
	int dim_calls = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("dim_lamp"), &TestBag::dim_lamp);
		ClassDB::bind_method(D_METHOD("get_done_signal"), &TestBag::get_done_signal);
		ClassDB::bind_method(D_METHOD("fire_done"), &TestBag::fire_done);
		ADD_SIGNAL(MethodInfo("done"));
	}
	bool _set(const StringName &p_name, const Variant &p_value) {
		values[String(p_name)] = p_value;
		return true;
	}
	bool _get(const StringName &p_name, Variant &r_ret) const {
		if (values.has(String(p_name))) {
			r_ret = values[String(p_name)];
			return true;
		}
		// A game's quest object answers an unknown flag with nothing, not an error.
		if (String(p_name).begins_with("_") || String(p_name) == "script") {
			return false;
		}
		r_ret = Variant();
		return true;
	}

public:
	void dim_lamp() { dim_calls++; }
	Signal get_done_signal() { return Signal(this, "done"); }
	void fire_done() { emit_signal("done"); }
};

// Collects what a runner announces.
class Sink : public Object {
	GDCLASS(Sink, Object);

public:
	Vector<String> cues;
	Vector<String> finished;
	Vector<String> errors;
	int lines = 0;
	int changes = 0;

	void on_cue(const String &p_name, const Array &p_args) {
		String s = p_name;
		for (int i = 0; i < p_args.size(); i++) {
			s += " " + String(p_args[i]);
		}
		cues.push_back(s);
	}
	void on_finished(const String &p_reason) { finished.push_back(p_reason); }
	void on_error(const String &p_message, const String &p_file, int p_line) { errors.push_back(p_message); }
	void on_line(const Dictionary &p_line) { lines++; }
	void on_changed() { changes++; }
};

static void register_test_classes() {
	static bool done = false;
	if (!done) {
		done = true;
		GDREGISTER_CLASS(TestBag);
	}
}

static String corpus_text(const String &p_name) {
	const String path = "modules/dialogue/examples/" + p_name;
	REQUIRE_MESSAGE(FileAccess::exists(path), "the corpus file is read from the repository root: ", path);
	return FileAccess::get_file_as_string(path);
}

static Ref<DialogueResource> from_text(const String &p_text, const String &p_path = String()) {
	Ref<DialogueResource> r;
	r.instantiate();
	if (!p_path.is_empty()) {
		r->set_path_cache(p_path);
	}
	r->set_source(p_text);
	return r;
}

static Ref<DialogueResource> corpus(const String &p_name) {
	return from_text(corpus_text(p_name), "res://dialogue/" + p_name);
}

static int count_problems(const Ref<DialogueResource> &p_res, const String &p_severity, const String &p_code = String()) {
	int n = 0;
	const Array problems = p_res->get_problems(false);
	for (int i = 0; i < problems.size(); i++) {
		const Dictionary d = problems[i];
		if (String(d["severity"]) == p_severity && (p_code.is_empty() || String(d["code"]) == p_code)) {
			n++;
		}
	}
	return n;
}

static Ref<TestBag> bag(const Dictionary &p_values = Dictionary()) {
	register_test_classes();
	Ref<TestBag> b;
	b.instantiate();
	b->values = p_values;
	return b;
}

// A runner with every corpus file on hand, as a game that preloads them would give it.
struct Rig {
	DialogueRunner *runner = nullptr;
	Sink *sink = nullptr;
	Ref<DialogueResource> marra, keeper_hall, shared, seagull, sven, fog, barks;
	Ref<TestBag> quest, player, lighthouse;
	Dictionary context;

	Rig() {
		register_test_classes();
		runner = memnew(DialogueRunner);
		sink = memnew(Sink);
		runner->connect("cue", callable_mp(sink, &Sink::on_cue));
		runner->connect("finished", callable_mp(sink, &Sink::on_finished));
		runner->connect("error_raised", callable_mp(sink, &Sink::on_error));
		runner->connect("line_started", callable_mp(sink, &Sink::on_line));
		runner->connect("changed", callable_mp(sink, &Sink::on_changed));
		marra = corpus("marra.talk");
		keeper_hall = corpus("keeper_hall.talk");
		shared = corpus("shared.talk");
		seagull = corpus("seagull_a.talk");
		sven = corpus("sven.talk");
		fog = corpus("fog.talk");
		barks = corpus("harbour_barks.talk");
		Dictionary res;
		res["keeper_hall"] = keeper_hall;
		res["shared"] = shared;
		res["lighthouse.cast"] = corpus("lighthouse.cast");
		res["jam.cast"] = corpus("jam.cast");
		res["harbour.cast"] = corpus("harbour.cast");
		runner->set_resources(res);
		runner->set_seed(7);
		quest = bag();
		player = bag(Dictionary({ { "coins", 0 } }));
		lighthouse = bag(Dictionary({ { "oil", 0 } }));
		context["Quest"] = quest;
		context["Player"] = player;
		context["Lighthouse"] = lighthouse;
	}
	~Rig() {
		memdelete(sink);
		memdelete(runner);
	}
	String text() const { return runner->get_plain(); }
	void next() { runner->advance(); }
};

static Vector<String> choice_texts(DialogueRunner *p_runner) {
	Vector<String> out;
	const Array c = p_runner->get_choices();
	for (int i = 0; i < c.size(); i++) {
		out.push_back(Dictionary(c[i])["plain"]);
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
// The parser and the writer

TEST_CASE("[Dialogue] every corpus file parses with no errors and says what it holds") {
	const char *files[] = { "marra.talk", "keeper_hall.talk", "seagull_a.talk", "sven.talk", "fog.talk", "harbour_barks.talk", "shared.talk", "jam.cast", "lighthouse.cast", "harbour.cast" };
	for (const char *f : files) {
		Ref<DialogueResource> r = corpus(f);
		INFO(f);
		CHECK(count_problems(r, "error") == 0);
		CHECK(r->is_valid());
	}
	Ref<DialogueResource> marra = corpus("marra.talk");
	CHECK(marra->get_node_names() == PackedStringArray({ "start", "keeper" }));
	CHECK(marra->get_pool_names() == PackedStringArray({ "marra_greeting" }));
	CHECK(marra->get_cast_files() == PackedStringArray({ "res://dialogue/lighthouse.cast" }));
	CHECK(Dictionary(marra->get_speakers()["marra"])["portrait"] == "res://art/marra.png");
	CHECK(Dictionary(marra->get_speakers()["marra"])["color"] == "#e6b450");
	CHECK(Dictionary(marra->get_speakers()["marra"])["name"] == "Marra");
	Ref<DialogueResource> seagull = corpus("seagull_a.talk");
	CHECK(seagull->get_node_names() == PackedStringArray({ "intro", "rumour", "scout", "use_box_of_chips", "use_shovel", "use_any" }));
}

TEST_CASE("[Dialogue] a line is read as speaker, mood, text, modifiers and tags") {
	Ref<DialogueResource> r = from_text(
			"node n {\n"
			"    //: A note for the translator.\n"
			"    sven (smug): \"Nice boat,\" says [b]Sven[/b], {Crew.count} of them.  [once] [if mood == \"hungry\"]  #id:sve-0002 #camera:wide\n"
			"}\n");
	const int node = r->find_node_id("n");
	const PackedInt32Array kids = r->get_children_ids(node);
	REQUIRE(kids.size() == 1);
	const Dictionary line = r->get_statement(kids[0]);
	CHECK(line["type"] == "line");
	CHECK(line["speaker"] == "sven");
	CHECK(line["mood"] == "smug");
	CHECK(line["text"] == "\"Nice boat,\" says [b]Sven[/b], {Crew.count} of them.");
	CHECK(bool(line["once"]));
	CHECK(line["cond"] == "mood == \"hungry\"");
	CHECK(Dictionary(line["tags"])["id"] == "sve-0002");
	CHECK(Dictionary(line["tags"])["camera"] == "wide");
	CHECK(PackedStringArray(line["notes"]) == PackedStringArray({ " A note for the translator." }));
}

TEST_CASE("[Dialogue] BBCode at the end of a line is text, not a modifier") {
	Ref<DialogueResource> r = from_text("node n {\n    a: Look [color=red]here[/color]  #id:a-1\n    b: Done [wait]\n}\n");
	const PackedInt32Array kids = r->get_children_ids(r->find_node_id("n"));
	CHECK(Dictionary(r->get_statement(kids[0]))["text"] == "Look [color=red]here[/color]");
	CHECK(Dictionary(r->get_statement(kids[1]))["text"] == "Done [wait]");
}

TEST_CASE("[Dialogue] parse, write and parse again give the same tree, for every corpus file") {
	const char *files[] = { "marra.talk", "keeper_hall.talk", "seagull_a.talk", "sven.talk", "fog.talk", "harbour_barks.talk", "shared.talk", "jam.cast", "lighthouse.cast", "harbour.cast" };
	for (const char *f : files) {
		INFO(f);
		const String original = corpus_text(f);
		Tree a;
		Vector<Diagnostic> da;
		a.parse(original, da);
		const String written = a.write();
		Tree b;
		Vector<Diagnostic> db;
		b.parse(written, db);
		CHECK(a.equals(b));
		CHECK(da.size() == db.size());
		CHECK(b.write() == written); // writing is stable
	}
}

TEST_CASE("[Dialogue] writing keeps comments, translator notes, line IDs, choices, conditions and blank lines") {
	Tree t;
	Vector<Diagnostic> d;
	t.parse(corpus_text("marra.talk"), d);
	const String out = t.write();
	CHECK(out.contains("// res://dialogue/marra.talk"));
	CHECK(out.contains("//: She means the lamp, not a person. Keep \"lantern\" in the translation.\n    marra (hopeful): Will you carry it?  #id:mar-0002"));
	CHECK(out.contains("- I will.  #id:mar-0003 {"));
	CHECK(out.contains("- Not today.  [once]  #id:mar-0005 {"));
	CHECK(out.contains("- I can buy oil.  [if Player.coins >= 3] [locked \"Costs 3 coins\"]  #id:mar-0008 {"));
	CHECK(out.contains("- [fallback]  #id:mar-0010 {"));
	CHECK(out.contains("set Player.coins -= 3"));
	CHECK(out.contains("do Lighthouse.dim_lamp()"));
	CHECK(out.contains("cue camera close_up marra"));
	CHECK(out.contains("pool marra_greeting {"));
	CHECK(out.contains("speaker marra \"Marra\" portrait:res://art/marra.png color:#e6b450 voice:marra_low"));
	CHECK(out.contains("}\n\nnode keeper {")); // a blank line between nodes stays
	// The note belongs to the line below it, and the writer puts it back above that line.
	Vector<Stmt *> lines = t.find_all(ST_LINE);
	bool found = false;
	for (Stmt *s : lines) {
		if (s->get_tag("id") == "mar-0002") {
			CHECK(s->notes.size() == 1);
			found = true;
		}
	}
	CHECK(found);
}

TEST_CASE("[Dialogue] if, else if and else are written the way they were read") {
	const String source =
			"node n {\n"
			"    if a == 1 {\n"
			"        x: one  #id:x-1\n"
			"    } else if a == 2 {\n"
			"        x: two  #id:x-2\n"
			"    } else {\n"
			"        x: many  #id:x-3\n"
			"    }\n"
			"}\n";
	Tree t;
	Vector<Diagnostic> d;
	t.parse(source, d);
	CHECK(d.size() == 0);
	CHECK(t.write() == source);
}

TEST_CASE("[Dialogue] a node with a guard keeps it, and layout positions travel in comment lines at the end") {
	Ref<DialogueResource> r = from_text("node a when x == 1 {\n    -> END\n}\n");
	r->set_node_position("a", Vector2(120.5, -40));
	const String written = r->write();
	CHECK(written.contains("node a  when x == 1 {"));
	CHECK(written.ends_with("//@layout a 120.5 -40\n"));
	Ref<DialogueResource> again = from_text(written);
	CHECK(again->has_node_position("a"));
	CHECK(again->get_node_position("a") == Vector2(120.5, -40));
	CHECK(again->get_node_positions().size() == 1);
	// The layout is not a comment a writer sees as a statement: the file still has one top-level item.
	CHECK(again->get_children_ids(0).size() == 1);
}

TEST_CASE("[Dialogue] a dialogue built with no text writes a file that reads back as the same tree") {
	Ref<DialogueResource> r;
	r.instantiate();
	r->add_speaker("marra", "Marra", Dictionary({ { "portrait", "res://art/marra.png" } }));
	const int start = r->add_node("start");
	const int line1 = r->add_line(start, "marra", "The lantern is failing.", "tired");
	CHECK(line1 > 0);
	r->add_line(start, "marra", "Will you carry it?", "hopeful");
	const int yes = r->add_choice(start, "I will.");
	const int no = r->add_choice(start, "Not today.");
	r->update_statement(no, Dictionary({ { "once", true } }));
	r->add_line(yes, "marra", "Then take it.");
	r->add_statement(yes, 0, -1, Dictionary({ { "type", "set" }, { "name", "Quest.lantern" }, { "op", "=" }, { "expr", "\"carried\"" } }));
	r->add_jump(yes, "END");
	r->add_jump(no, "start");
	const int other = r->add_node("other", "Quest.lantern == \"carried\"");
	r->add_statement(other, 0, -1, Dictionary({ { "type", "cue" }, { "name", "camera" }, { "args", Array({ "close up", "marra" }) } }));
	r->add_statement(other, 0, -1, Dictionary({ { "type", "do" }, { "expr", "Lighthouse.dim_lamp()" } }));
	r->add_statement(other, 0, -1, Dictionary({ { "type", "comment" }, { "text", " the end" } }));
	r->set_node_position("start", Vector2(0, 0));
	r->set_node_position("other", Vector2(300, 80));
	CHECK(r->assign_line_ids("mar") == 5);

	const String text = r->get_source();
	CHECK(text.contains("speaker marra \"Marra\" portrait:res://art/marra.png"));
	CHECK(text.contains("marra (tired): The lantern is failing.  #id:mar-0001"));
	CHECK(text.contains("- Not today.  [once]  #id:mar-0005 {"));
	CHECK(text.contains("set Quest.lantern = \"carried\""));
	CHECK(text.contains("cue camera \"close up\" marra"));

	Ref<DialogueResource> back = from_text(text);
	CHECK(back->is_valid());
	CHECK(count_problems(back, "error") == 0);
	CHECK(r->get_tree().equals(back->get_tree()));
	CHECK(back->write() == text);
	CHECK(back->get_node_position("other") == Vector2(300, 80));
}

TEST_CASE("[Dialogue] an editor can move, rename and delete statements and the file stays valid") {
	Ref<DialogueResource> r = from_text(
			"node a {\n    x: one  #id:x-1\n    x: two  #id:x-2\n    -> b\n}\n\nnode b {\n    x: three  #id:x-3\n}\n");
	const int a = r->find_node_id("a");
	const int b = r->find_node_id("b");
	PackedInt32Array kids = r->get_children_ids(a);
	REQUIRE(kids.size() == 3);
	// Move the first line to the other node, to the front.
	CHECK(r->move_statement(kids[0], b, 0, 0) == OK);
	CHECK(r->get_children_ids(a).size() == 2);
	CHECK(r->get_children_ids(b).size() == 2);
	CHECK(Dictionary(r->get_statement(r->get_children_ids(b)[0]))["text"] == "one");
	// A node cannot be moved into itself.
	ERR_PRINT_OFF;
	CHECK(r->move_statement(a, a, 0, 0) != OK);
	ERR_PRINT_ON;
	// Renaming a node renames the jumps to it.
	CHECK(r->rename_node("b", "hall") == 1);
	CHECK(r->get_source().contains("-> hall"));
	CHECK(r->get_source().contains("node hall {"));
	CHECK(r->remove_statement(r->get_children_ids(a)[1]) == OK); // the jump
	Ref<DialogueResource> back = from_text(r->get_source());
	CHECK(r->get_tree().equals(back->get_tree()));
	CHECK(count_problems(back, "error") == 0);
}

TEST_CASE("[Dialogue] assigning line IDs never repeats one") {
	Ref<DialogueResource> r = from_text("node a {\n    x: one  #id:abc-0007\n    x: two\n    - pick\n}\n");
	CHECK(r->assign_line_ids("abc") == 2);
	CHECK(r->get_line_ids() == PackedStringArray({ "abc-0007", "abc-0008", "abc-0009" }));
	// Delete the last one: the next one made is still above it.
	const int a = r->find_node_id("a");
	PackedInt32Array kids = r->get_children_ids(a);
	r->remove_statement(kids[1]);
	r->add_line(a, "x", "three");
	CHECK(r->assign_line_ids("abc") == 1);
	CHECK(r->get_line_ids().has("abc-0010"));
	CHECK(r->write().contains("//@next-id 10"));
}

// ---------------------------------------------------------------------------------------------------------------------------
// Problems

TEST_CASE("[Dialogue] problems have a file, a line and a column") {
	Ref<DialogueResource> r = from_text(
			"node a {\n"
			"    x: fine  #id:x-1\n"
			"    x: no id here\n"
			"        -> nowhere\n"
			"    if (1 +) {\n"
			"    }\n"
			"    this is not a statement\n"
			"}\n",
			"res://dialogue/t.talk");
	const Array problems = r->get_problems(false);
	bool no_id = false, unknown = false, expr = false, junk = false;
	for (int i = 0; i < problems.size(); i++) {
		const Dictionary p = problems[i];
		CHECK(p["file"] == "res://dialogue/t.talk");
		const String code = p["code"];
		if (code == "line.no_id") {
			no_id = true;
			CHECK(int(p["line"]) == 3);
			CHECK(int(p["column"]) == 5);
			CHECK(p["severity"] == "warning");
		} else if (code == "target.unknown") {
			unknown = true;
			CHECK(int(p["line"]) == 4);
			CHECK(int(p["column"]) == 9);
			CHECK(p["severity"] == "error");
		} else if (code == "expr.syntax") {
			expr = true;
			CHECK(int(p["line"]) == 5);
		} else if (code == "parse.unexpected") {
			junk = true;
			CHECK(int(p["line"]) == 7);
			CHECK(p["severity"] == "error");
		}
	}
	CHECK(no_id);
	CHECK(unknown);
	CHECK(expr);
	CHECK(junk);
	CHECK_FALSE(r->is_valid());
}

TEST_CASE("[Dialogue] marra.talk has exactly one line without an ID, and it is the one the syntax study left out on purpose") {
	Ref<DialogueResource> r = corpus("marra.talk");
	CHECK(count_problems(r, "warning", "line.no_id") == 1);
	CHECK(count_problems(r, "error") == 0);
	const Array problems = r->get_problems(false);
	for (int i = 0; i < problems.size(); i++) {
		const Dictionary p = problems[i];
		if (p["code"] == "line.no_id") {
			CHECK(String(corpus_text("marra.talk").split("\n")[int(p["line"]) - 1]).contains("You have said all there is to say"));
		}
	}
}

TEST_CASE("[Dialogue] an unclosed block and a stray brace are reported where they are") {
	Ref<DialogueResource> r = from_text("node a {\n    x: hi  #id:x-1\n");
	Array p = r->get_problems(false);
	bool unclosed = false;
	for (int i = 0; i < p.size(); i++) {
		if (Dictionary(p[i])["code"] == "parse.unclosed") {
			unclosed = true;
			CHECK(int(Dictionary(p[i])["line"]) == 1);
		}
	}
	CHECK(unclosed);
	Ref<DialogueResource> s = from_text("node a {\n}\n}\n");
	CHECK_FALSE(s->is_valid());
}

TEST_CASE("[Dialogue] highlighting marks the parts of a line") {
	Vector<HighlightSpan> spans;
	const String line = "    marra (tired): Mind the {item.name}.  [once]  #id:mar-0001";
	highlight_line(line, spans);
	auto kind_at = [&](int p_at) {
		for (const HighlightSpan &s : spans) {
			if (p_at >= s.start && p_at < s.end) {
				return s.kind;
			}
		}
		return HK_TEXT;
	};
	CHECK(kind_at(line.find("marra")) == HK_SPEAKER);
	CHECK(kind_at(line.find("tired")) == HK_MOOD);
	CHECK(kind_at(line.find("{item")) == HK_INTERP);
	CHECK(kind_at(line.find("[once]")) == HK_MODIFIER);
	CHECK(kind_at(line.find("#id")) == HK_ID);
	CHECK(kind_at(line.find("Mind")) == HK_TEXT);
	spans.clear();
	highlight_line("// a comment", spans);
	CHECK(spans.size() == 1);
	CHECK(spans[0].kind == HK_COMMENT);
	spans.clear();
	highlight_line("node start  when a == 1 {", spans);
	CHECK(spans[0].kind == HK_KEYWORD);
	CHECK(spans[1].kind == HK_NAME);
}

// A comment after code (task 797).

static Stmt *first_of(const Tree &p_tree, StmtType p_type) {
	Vector<Stmt *> found = p_tree.find_all(p_type);
	REQUIRE(found.size() > 0);
	return found[0];
}

TEST_CASE("[Dialogue] a comment after code is kept on every kind of line, and writes back where it was") {
	const String source =
			"use cast \"res://dialogue/lighthouse.cast\" // the shared crew\n"
			"speaker marra \"Marra\" portrait:res://art/marra.png // a path with // in it\n"
			"\n"
			"node start  when a == 1 { // the guard\n"
			"    set a += 1 // count it\n"
			"    do Lighthouse.dim_lamp() // dim it\n"
			"    cue camera close_up marra // the shot\n"
			"    call other // runs it\n"
			"    if a == 2 { // two\n"
			"        marra: Hello  #id:mar-0001 // after a tag\n"
			"    } else if a == 3 { // three\n"
			"        marra: Hi  [once]  #id:mar-0002 // after a modifier\n"
			"    }\n"
			"    - Yes  [once]  #id:mar-0003 // a choice\n"
			"    - Maybe  [if a > 1] { // a choice with a body\n"
			"        -> start // loop\n"
			"    }\n"
			"    -> END // done\n"
			"}\n"
			"\n"
			"pool barks { // a pool\n"
			"    marra: Oi  #id:mar-0004 // a bark\n"
			"}\n"
			"\n"
			"node other {\n"
			"    -> END\n"
			"}\n";
	Tree t;
	Vector<Diagnostic> d;
	t.parse(source, d);
	for (const Diagnostic &x : d) {
		INFO(x.message);
		CHECK_FALSE(x.severity == Diagnostic::SEV_ERROR);
	}
	CHECK(first_of(t, ST_USE_CAST)->comment == " the shared crew");
	CHECK(first_of(t, ST_USE_CAST)->name == "res://dialogue/lighthouse.cast");
	CHECK(first_of(t, ST_SPEAKER)->comment == " a path with // in it");
	CHECK(first_of(t, ST_SPEAKER)->get_prop("portrait") == "res://art/marra.png");
	CHECK(first_of(t, ST_NODE)->comment == " the guard");
	CHECK(first_of(t, ST_NODE)->expr == "a == 1");
	CHECK(first_of(t, ST_SET)->comment == " count it");
	CHECK(first_of(t, ST_SET)->expr == "1");
	CHECK(first_of(t, ST_DO)->comment == " dim it");
	CHECK(first_of(t, ST_DO)->expr == "Lighthouse.dim_lamp()");
	CHECK(first_of(t, ST_CUE)->comment == " the shot");
	CHECK(first_of(t, ST_CUE)->args == Vector<String>({ "close_up", "marra" }));
	CHECK(first_of(t, ST_CALL)->comment == " runs it");
	CHECK(first_of(t, ST_CALL)->target == "other");
	CHECK(first_of(t, ST_IF)->comment == " two");
	CHECK(first_of(t, ST_IF)->expr == "a == 2");
	CHECK(first_of(t, ST_POOL)->comment == " a pool");
	Vector<Stmt *> lines = t.find_all(ST_LINE);
	REQUIRE(lines.size() == 3);
	CHECK(lines[0]->comment == " after a tag");
	CHECK(lines[0]->text == "Hello");
	CHECK(lines[1]->comment == " after a modifier");
	CHECK(lines[1]->once);
	Vector<Stmt *> choices = t.find_all(ST_CHOICE);
	REQUIRE(choices.size() == 2);
	CHECK(choices[0]->comment == " a choice");
	CHECK(choices[0]->once);
	CHECK(choices[1]->comment == " a choice with a body");
	CHECK(choices[1]->braced);
	CHECK(choices[1]->cond == "a > 1");
	Vector<Stmt *> jumps = t.find_all(ST_JUMP);
	REQUIRE(jumps.size() == 3);
	CHECK(jumps[0]->comment == " loop");
	CHECK(jumps[0]->target == "start");
	CHECK(jumps[1]->comment == " done");
	// The `else if` has its own.
	Vector<Stmt *> ifs = t.find_all(ST_IF);
	REQUIRE(ifs.size() == 2);
	CHECK(ifs[1]->elif);
	CHECK(ifs[1]->comment == " three");
	CHECK(ifs[1]->expr == "a == 3");

	CHECK(t.write() == source);
	Tree again;
	Vector<Diagnostic> d2;
	again.parse(t.write(), d2);
	CHECK(t.equals(again));
	CHECK(d2.size() == d.size());
}

TEST_CASE("[Dialogue] a `//` inside quotes or a path is not a comment, and a bare `//` with no space before it is not either") {
	Tree t;
	Vector<Diagnostic> d;
	t.parse(
			"node n {\n"
			"    set url = \"http://a.b // c\" // the real comment\n"
			"    do Game.open('http://x //y') // another\n"
			"    cue open http://x.y // after a url\n"
			"    set path = \"res://a\"\n"
			"    cue open http://x.y//z\n"
			"}\n",
			d);
	CHECK(d.size() == 0);
	Vector<Stmt *> sets = t.find_all(ST_SET);
	REQUIRE(sets.size() == 2);
	CHECK(sets[0]->expr == "\"http://a.b // c\"");
	CHECK(sets[0]->comment == " the real comment");
	CHECK(sets[1]->comment == "");
	CHECK(first_of(t, ST_DO)->expr == "Game.open('http://x //y')");
	CHECK(first_of(t, ST_DO)->comment == " another");
	Vector<Stmt *> cues = t.find_all(ST_CUE);
	REQUIRE(cues.size() == 2);
	CHECK(cues[0]->args == Vector<String>({ "http://x.y" }));
	CHECK(cues[0]->comment == " after a url");
	CHECK(cues[1]->args == Vector<String>({ "http://x.y//z" }));
	CHECK(cues[1]->comment == "");
	Tree again;
	Vector<Diagnostic> d2;
	again.parse(t.write(), d2);
	CHECK(t.equals(again));
}

TEST_CASE("[Dialogue] speech keeps a `//`: a comment follows only a modifier, a tag or the `{` of a choice") {
	Tree t;
	Vector<Diagnostic> d;
	t.parse(
			"node n {\n"
			"    a: Read http://example.com/a // not a comment\n"
			"    a: Wait // what  [once]\n"
			"    a: Wait // what  #id:a-1 // a comment\n"
			"    a: Look #cool \\// that  #id:a-2\n"
			"    - Go // on\n"
			"    - Go // on  [once] // a comment\n"
			"    - Go // on { // a comment\n"
			"    }\n"
			"}\n",
			d);
	CHECK(d.size() == 0);
	Vector<Stmt *> lines = t.find_all(ST_LINE);
	REQUIRE(lines.size() == 4);
	CHECK(lines[0]->text == "Read http://example.com/a // not a comment");
	CHECK(lines[0]->comment == "");
	CHECK(lines[1]->text == "Wait // what");
	CHECK(lines[1]->once);
	CHECK(lines[1]->comment == "");
	CHECK(lines[2]->text == "Wait // what");
	CHECK(lines[2]->comment == " a comment");
	CHECK(lines[3]->text == "Look #cool // that");
	Vector<Stmt *> choices = t.find_all(ST_CHOICE);
	REQUIRE(choices.size() == 3);
	CHECK(choices[0]->text == "Go // on");
	CHECK(choices[0]->comment == "");
	CHECK(choices[1]->text == "Go // on");
	CHECK(choices[1]->once);
	CHECK(choices[1]->comment == " a comment");
	CHECK(choices[2]->text == "Go // on");
	CHECK(choices[2]->braced);
	CHECK(choices[2]->comment == " a comment");
	Tree again;
	Vector<Diagnostic> d2;
	again.parse(t.write(), d2);
	CHECK(t.equals(again));
}

TEST_CASE("[Dialogue] speech that a comment would swallow is escaped by the writer and reads back the same") {
	Ref<DialogueResource> r;
	r.instantiate();
	const int n = r->add_node("n");
	const Vector<String> texts = { "Look #cool // that", "Say [once] // now", "a // b", "x \\// y", "x \\\\// y", "// start", "\\// start", "tricky #a // b #c // d", "{ // brace" };
	for (const String &text : texts) {
		r->add_line(n, "a", text);
		r->add_choice(n, text);
		const int line = r->add_line(n, "a", text);
		r->update_statement(line, Dictionary({ { "comment", " kept" } }));
		const int choice = r->add_choice(n, text);
		r->update_statement(choice, Dictionary({ { "comment", " kept too" } }));
	}
	const String written = r->write();
	Ref<DialogueResource> back = from_text(written);
	CHECK(count_problems(back, "error") == 0);
	const Tree &a = r->get_tree();
	const Tree &b = back->get_tree();
	Vector<Stmt *> la = a.find_all(ST_LINE);
	Vector<Stmt *> lb = b.find_all(ST_LINE);
	REQUIRE(la.size() == lb.size());
	for (int i = 0; i < la.size(); i++) {
		INFO(la[i]->text);
		CHECK(lb[i]->text == la[i]->text);
	}
	Vector<Stmt *> ca = a.find_all(ST_CHOICE);
	Vector<Stmt *> cb = b.find_all(ST_CHOICE);
	REQUIRE(ca.size() == cb.size());
	for (int i = 0; i < ca.size(); i++) {
		INFO(ca[i]->text);
		CHECK(cb[i]->text == ca[i]->text);
	}
	CHECK(back->write() == written);
	// "a // b" and "Wait" are plain speech: nothing is escaped that need not be.
	CHECK(written.contains("a: a // b"));
}

TEST_CASE("[Dialogue] a comment given to a line that has nothing for it to follow is written above the line, not into its text") {
	Ref<DialogueResource> r;
	r.instantiate();
	const int n = r->add_node("n");
	const int line = r->add_line(n, "a", "Hello there");
	r->update_statement(line, Dictionary({ { "comment", " check this" } }));
	const String written = r->write();
	CHECK(written.contains("    // check this\n    a: Hello there\n"));
	Ref<DialogueResource> back = from_text(written);
	const Dictionary l = back->get_statement(back->get_children_ids(back->find_node_id("n"))[1]);
	CHECK(l["text"] == "Hello there");
	// With an ID it can sit after it.
	r->assign_line_ids("a");
	CHECK(r->write().contains("a: Hello there  #id:a-0001 // check this\n"));
}

TEST_CASE("[Dialogue] the edit API keeps a comment after code, and a comment can be set and cleared") {
	Ref<DialogueResource> r = from_text(
			"node n {\n"
			"    set a = 1 // first\n"
			"    call m // second\n"
			"    -> END // third\n"
			"}\n"
			"node m {\n"
			"    -> END\n"
			"}\n");
	const int n = r->find_node_id("n");
	const PackedInt32Array kids = r->get_children_ids(n);
	REQUIRE(kids.size() == 3);
	CHECK(Dictionary(r->get_statement(kids[0]))["comment"] == " first");
	// What the graph editor does: change one field, move a row, rename the node.
	r->update_statement(kids[0], Dictionary({ { "expr", "2" } }));
	r->move_statement(kids[2], n, 0, 0);
	r->rename_node("n", "q");
	String out = r->write();
	CHECK(out.contains("set a = 2 // first\n"));
	CHECK(out.contains("call m // second\n"));
	CHECK(out.contains("-> END // third\n"));
	CHECK(out.find("-> END // third") < out.find("set a = 2"));
	r->update_statement(kids[1], Dictionary({ { "comment", "" } }));
	CHECK(r->write().contains("call m\n"));
	r->update_statement(kids[1], Dictionary({ { "comment", " again" } }));
	CHECK(r->write().contains("call m // again\n"));
	// Copying the tree keeps it too.
	Tree copy;
	copy.copy_from(r->get_tree());
	CHECK(copy.equals(r->get_tree()));
	CHECK(copy.write().contains("set a = 2 // first\n"));
}

TEST_CASE("[Dialogue] a `}` line cannot take a comment, and says so") {
	Tree t;
	Vector<Diagnostic> d;
	t.parse("node n {\n    if a {\n        -> END\n    } // end if\n}\n", d);
	bool found = false;
	for (const Diagnostic &x : d) {
		found = found || (x.code == "parse.close" && x.line == 4);
	}
	CHECK(found);
}

TEST_CASE("[Dialogue] highlighting marks a comment after code, and not a `//` in a path or speech") {
	auto kind_at = [](const Vector<HighlightSpan> &p_spans, int p_at) {
		for (const HighlightSpan &s : p_spans) {
			if (p_at >= s.start && p_at < s.end) {
				return s.kind;
			}
		}
		return HK_TEXT;
	};
	Vector<HighlightSpan> spans;
	String line = "    set a = 1 // count it";
	highlight_line(line, spans);
	CHECK(kind_at(spans, line.find("set")) == HK_KEYWORD);
	CHECK(kind_at(spans, line.find("// count")) == HK_COMMENT);
	CHECK(kind_at(spans, line.find("count it")) == HK_COMMENT);
	spans.clear();
	line = "    speaker marra \"Marra\" portrait:res://art/marra.png // her";
	highlight_line(line, spans);
	CHECK(kind_at(spans, line.find("res://")) != HK_COMMENT);
	CHECK(kind_at(spans, line.find("// her")) == HK_COMMENT);
	spans.clear();
	line = "    marra: Read http://x.y // here  [once]  #id:a-1 // a comment";
	highlight_line(line, spans);
	CHECK(kind_at(spans, line.find("http")) == HK_TEXT);
	CHECK(kind_at(spans, line.find("// here")) == HK_TEXT);
	CHECK(kind_at(spans, line.find("[once]")) == HK_MODIFIER);
	CHECK(kind_at(spans, line.find("#id")) == HK_ID);
	CHECK(kind_at(spans, line.find("// a comment")) == HK_COMMENT);
	spans.clear();
	line = "    - Go on { // then";
	highlight_line(line, spans);
	CHECK(kind_at(spans, line.find("{")) == HK_PUNCT);
	CHECK(kind_at(spans, line.find("// then")) == HK_COMMENT);
	spans.clear();
	line = "    -> END // done";
	highlight_line(line, spans);
	CHECK(kind_at(spans, line.find("END")) == HK_NAME);
	CHECK(kind_at(spans, line.find("// done")) == HK_COMMENT);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The runner

TEST_CASE("[Dialogue][Runner] marra: lines, a cue, choices with a locked reason, `set`, `do` and the end") {
	Rig rig;
	DialogueRunner *run = rig.runner;
	CHECK(run->start(rig.marra, "start", rig.context) == OK);
	CHECK(run->is_active());
	CHECK(rig.sink->cues == Vector<String>({ "camera close_up marra" }));
	CHECK(run->get_speaker() == "Marra");
	CHECK(run->get_speaker_id() == "marra");
	CHECK(run->get_plain() == "The lantern is failing.");
	CHECK(run->get_mood() == "tired");
	CHECK(run->get_portrait() == "res://art/marra.png");
	CHECK(run->get_color() == "#e6b450");
	CHECK(run->get_voice() == "marra_low");
	CHECK(run->get_line_id() == "mar-0001");
	CHECK(run->can_advance());
	CHECK_FALSE(run->has_choices());
	run->advance();
	CHECK(run->get_plain() == "Will you carry it?");
	CHECK(run->get_mood() == "hopeful");
	run->advance();
	REQUIRE(run->has_choices());
	// "What happened to the last keeper?" is hidden (no Quest.met_keeper); the oil is shown, greyed, with its reason; the fallback is not needed.
	CHECK(choice_texts(run) == Vector<String>({ "I will.", "Not today.", "I can buy oil." }));
	const Dictionary oil = run->get_choices()[2];
	CHECK_FALSE(bool(oil["enabled"]));
	CHECK(bool(oil["locked"]));
	CHECK(oil["reason"] == "Costs 3 coins");
	CHECK(run->choose(2) == false); // a greyed choice cannot be taken
	CHECK(run->has_choices());
	CHECK(run->choose(0));
	CHECK(rig.quest->values["lantern"] == "carried");
	CHECK(rig.lighthouse->dim_calls == 1);
	CHECK(rig.sink->cues.size() == 2);
	CHECK(rig.sink->cues[1] == "anim marra hand_over");
	CHECK(run->get_plain() == "Then take it, and mind the wick.");
	CHECK(run->get_speaker() == "Marra");
	CHECK(run->get_mood() == "");
	run->advance();
	CHECK_FALSE(run->is_active());
	CHECK(rig.sink->finished == Vector<String>({ "end" }));
	CHECK(String(" | ").join(rig.sink->errors) == "");
}

TEST_CASE("[Dialogue][Runner] a `[once]` choice goes after it is taken, a loop `-> start` comes back, and a guard shows a choice") {
	Rig rig;
	DialogueRunner *run = rig.runner;
	run->start(rig.marra, "start", rig.context);
	rig.next();
	rig.next();
	CHECK(run->choose(1)); // Not today.
	CHECK(run->get_plain() == "Then it goes dark with me.");
	CHECK(run->get_mood() == "tired");
	rig.next(); // -> start
	CHECK(run->get_plain() == "The lantern is failing.");
	rig.next();
	rig.next();
	CHECK(choice_texts(run) == Vector<String>({ "I will.", "I can buy oil." })); // "Not today." is spent
	// With coins and the keeper met, the other two show.
	rig.player->values["coins"] = 3;
	rig.quest->values["met_keeper"] = true;
	run->stop();
	run->start(rig.marra, "start", rig.context);
	rig.next();
	rig.next();
	CHECK(choice_texts(run) == Vector<String>({ "I will.", "What happened to the last keeper?", "I can buy oil." }));
	CHECK(bool(Dictionary(run->get_choices()[2])["enabled"]));
	CHECK(run->choose(2)); // buy oil: set Player.coins -= 3, set Lighthouse.oil += 1, then back to start
	CHECK(rig.player->values["coins"] == Variant(0));
	CHECK(rig.lighthouse->values["oil"] == Variant(1));
	CHECK(run->get_plain() == "That will last the night. Perhaps two.");
}

TEST_CASE("[Dialogue][Runner] a conversation with a comment after its code plays as it would without them") {
	Rig rig;
	DialogueRunner *run = rig.runner;
	Ref<DialogueResource> r = from_text(
			"speaker a \"A\" // who\n"
			"node start { // go\n"
			"    set Player.coins += 2 // pay\n"
			"    if Player.coins == 2 { // paid\n"
			"        a: Paid.  #id:a-0001 // said once\n"
			"    } else { \n"
			"        a: Not paid.  #id:a-0002\n"
			"    }\n"
			"    cue shake hard // the shake\n"
			"    - Go on // no comment, this is speech  #id:a-0003 // but this is\n"
			"    - Leave  [once]  #id:a-0004 { // leaves\n"
			"        -> END // bye\n"
			"    }\n"
			"}\n");
	CHECK(count_problems(r, "error") == 0);
	run->start(r, "start", rig.context);
	CHECK(run->get_plain() == "Paid.");
	CHECK(rig.player->values["coins"] == Variant(2));
	rig.next();
	CHECK(rig.sink->cues == Vector<String>({ "shake hard" }));
	CHECK(choice_texts(run) == Vector<String>({ "Go on // no comment, this is speech", "Leave" }));
}

TEST_CASE("[Dialogue][Runner] a `[fallback]` choice shows only when nothing else can be chosen") {
	Ref<DialogueResource> r = from_text(
			"node start {\n"
			"    - Take the key  [once]  #id:k-1 {\n"
			"        a: You take it.  #id:k-3\n"
			"        -> start\n"
			"    }\n"
			"    - Open the door  [if has_key]  #id:k-2 {\n"
			"        a: It opens.  #id:k-4\n"
			"    }\n"
			"    - Walk away  [fallback]  #id:k-5 {\n"
			"        a: You leave.  #id:k-6\n"
			"    }\n"
			"}\n");
	DialogueRunner *run = memnew(DialogueRunner);
	run->start(r);
	CHECK(choice_texts(run) == Vector<String>({ "Take the key" }));
	run->choose(0);
	run->advance();
	// The key is taken, `has_key` is still nothing: only the fallback is left.
	CHECK(choice_texts(run) == Vector<String>({ "Walk away" }));
	run->choose(0);
	CHECK(run->get_plain() == "You leave.");
	memdelete(run);
}

TEST_CASE("[Dialogue][Runner] a jump into another file, `if seen()`, and the end of a conversation across files") {
	Rig rig;
	DialogueRunner *run = rig.runner;
	rig.quest->values["met_keeper"] = true;
	run->start(rig.marra, "keeper", rig.context);
	CHECK(run->get_plain() == "Orsk kept it forty years."); // seen("keeper") is 0 the first time inside
	rig.next();
	CHECK(run->get_plain() == "One night he went down to the rocks, and the lamp stayed lit without him.");
	rig.next();
	CHECK(rig.sink->cues[rig.sink->cues.size() - 1] == "sound lamp_hum");
	CHECK(run->get_plain() == "It has not gone out since, and it should have.");
	CHECK(run->get_mood() == "afraid");
	rig.next();
	CHECK(rig.quest->values["keeper_story"] == Variant(true));
	CHECK(run->get_speaker() == "Orsk"); // keeper_hall.talk declares him
	CHECK(run->get_plain() == "Who is on my stairs?");
	CHECK(run->get_file() == "res://dialogue/keeper_hall.talk");
	rig.next();
	REQUIRE(run->has_choices());
	run->choose(0);
	CHECK(run->get_plain() == "Then you may stay.");
	rig.next();
	CHECK_FALSE(run->is_active());
	// Come back: this time the node has been seen.
	run->start(rig.marra, "keeper", rig.context);
	CHECK(run->get_plain() == "I told you. Do not make me say it twice.");
	CHECK(run->get_visit_count("keeper") == 2);
}

TEST_CASE("[Dialogue][Runner] the Wild Jam conversations: the node is chosen by its `when`, and the text uses what the game handed in") {
	Rig rig;
	DialogueRunner *run = rig.runner;
	Dictionary item;
	item["name"] = "box of chips";
	Dictionary ctx;
	ctx["item"] = item;
	ctx["grade"] = "great";
	ctx["steve"] = "no";
	rig.runner->set_variable("mood", "full");
	CHECK(run->start(rig.seagull, "use_box_of_chips", ctx) == OK);
	CHECK(run->get_text() == "You throw the [color=green]box of chips[/color].");
	CHECK(run->get_html() == "You throw the <span style=\"color: green\">box of chips</span>.");
	CHECK(run->get_plain() == "You throw the box of chips.");
	rig.next();
	rig.next();
	CHECK(run->get_plain() == "You leave hastily while the brawl continues.");
	rig.next();
	CHECK_FALSE(run->is_active()); // grade is "great", so the `fine` line is not said

	ctx["grade"] = "fine";
	run->start(rig.seagull, "use_box_of_chips", ctx);
	rig.next();
	rig.next();
	rig.next();
	CHECK(run->get_plain() == "Half of them are too full to join in, and see you off personally.");
	rig.next();

	// Nothing starts when no node of that name passes its `when`.
	ctx["grade"] = "hilarious";
	CHECK(run->start(rig.seagull, "use_box_of_chips", ctx) == ERR_UNAVAILABLE);
	CHECK(run->start(rig.seagull, "use_shovel", ctx) == OK);
	CHECK(run->get_plain().begins_with("You swing the box of chips heroically."));
	rig.next();
	CHECK(rig.sink->cues[rig.sink->cues.size() - 1] == "anim steve laugh");
	CHECK_FALSE(run->is_active());
	CHECK(run->start(rig.seagull, "nope", ctx) == ERR_DOES_NOT_EXIST);
}

TEST_CASE("[Dialogue][Runner] `call` runs another file's node and comes back") {
	Rig rig;
	DialogueRunner *run = rig.runner;
	Dictionary ctx;
	ctx["grade"] = "bad";
	ctx["item"] = Dictionary({ { "name", "shovel" } });
	CHECK(run->start(rig.seagull, "use_any", ctx) == OK);
	rig.next();
	CHECK(run->get_plain() == "The gulls now focus on the poor soul, and launch another attack.");
	rig.next();
	CHECK(run->get_plain() == "The crew groan, all together, like a door."); // shared.talk
	CHECK(run->get_file() == "res://dialogue/shared.talk");
	CHECK(run->get_node_name() == "crew_groan");
	rig.next();
	CHECK(run->get_plain() == "You continue your journey, but the atmosphere on the ship has soured considerably...");
	CHECK(run->get_node_name() == "use_any");
	rig.next();
	CHECK_FALSE(run->is_active());
}

TEST_CASE("[Dialogue][Runner] `set x = ...pick_random()` and the intro of a jam conversation") {
	Rig rig;
	DialogueRunner *run = rig.runner;
	CHECK(run->start(rig.seagull, "intro") == OK);
	const String mood = run->get_variable("mood");
	CHECK((mood == "hungry" || mood == "full"));
	int said = 0;
	String tell;
	while (run->is_active() && said < 20) {
		if (run->get_speaker_id() == "tell") {
			tell = run->get_plain();
		}
		said++;
		rig.next();
	}
	CHECK(said == 5); // three narrator lines, one `tell` line, one more narrator line (the `party` line is skipped)
	CHECK(tell.begins_with(mood == "hungry" ? "They look like" : "They've clearly"));
	CHECK(rig.sink->cues[rig.sink->cues.size() - 1] == "show_item_selection");
	CHECK(String(" | ").join(rig.sink->errors) == "");
}

TEST_CASE("[Dialogue][Runner] a pool says the most specific line that passes, not the one just said, once only when asked, and cools down") {
	Rig rig;
	DialogueRunner *run = rig.runner;
	Dictionary clock = Dictionary({ { "hour", 9 } });
	Dictionary weather = Dictionary({ { "raining", false } });
	rig.context["Clock"] = clock;
	rig.context["Weather"] = weather;
	rig.quest->values["lantern"] = "none";
	String last;
	for (int i = 0; i < 6; i++) {
		CHECK(run->start(rig.barks, "dockhand_passing", rig.context) == OK);
		const String said = run->get_plain();
		// Morning and the rain line both have a condition; "Mind the rope" has none, so it is never picked while they pass.
		CHECK((said == "Morning." || said == "Rain by noon, they say."));
		CHECK(said != last);
		last = said;
		CHECK(run->get_speaker() == "Dockhand");
		// Straight after, the pool is cooling down.
		rig.next();
		CHECK_FALSE(run->is_active());
		CHECK(run->start(rig.barks, "dockhand_passing", rig.context) == ERR_UNAVAILABLE);
		run->tick(21.0);
	}
	// A line that is `[once]` and has a condition beats the rest, then is gone.
	rig.quest->values["lantern"] = "carried";
	CHECK(run->start(rig.barks, "dockhand_passing", rig.context) == OK);
	CHECK(run->get_plain() == "Is that a real lantern?");
	CHECK(run->get_mood() == "surprised");
	rig.next();
	run->tick(21.0);
	CHECK(run->start(rig.barks, "dockhand_passing", rig.context) == OK);
	CHECK(run->get_plain() != "Is that a real lantern?");
}

TEST_CASE("[Dialogue][Runner] a pool is also a jump target, and `call` of a pool that cannot say anything goes straight on") {
	Ref<DialogueResource> r = from_text(
			"node start {\n"
			"    call quiet\n"
			"    a: after  #id:a-1\n"
			"    -> loud\n"
			"}\n"
			"pool quiet {\n"
			"    b: never  [if false]  #id:b-1\n"
			"}\n"
			"pool loud {\n"
			"    b: hello  #id:b-2\n"
			"}\n");
	DialogueRunner *run = memnew(DialogueRunner);
	run->start(r);
	CHECK(run->get_plain() == "after");
	run->advance();
	CHECK(run->get_plain() == "hello");
	run->advance();
	CHECK_FALSE(run->is_active());
	memdelete(run);
}

TEST_CASE("[Dialogue][Runner] conversation variables, `set` operators, and bare names that nothing has") {
	Ref<DialogueResource> r = from_text(
			"node start {\n"
			"    set n = 2\n"
			"    set n += 3\n"
			"    set n *= 2\n"
			"    set n -= 1\n"
			"    set s = \"a\"\n"
			"    set s += \"b\"\n"
			"    a: n is {n}, s is {s}, steve is {steve}.  #id:a-1\n"
			"    a: {n + 1} {n > 5}  [if nothing_set_this]  #id:a-2\n"
			"    a: second {seen(\"start\")}  #id:a-3\n"
			"}\n");
	DialogueRunner *run = memnew(DialogueRunner);
	run->start(r);
	CHECK(run->get_plain() == "n is 9, s is ab, steve is <null>.");
	run->advance();
	CHECK(run->get_plain() == "second 0"); // the line with an unset name is skipped; seen() is about visits before this one
	CHECK(run->get_variable("n") == Variant(9));
	memdelete(run);
}

TEST_CASE("[Dialogue][Runner] `do` that returns a signal waits for it") {
	Rig rig;
	Ref<TestBag> door = bag();
	rig.context["Door"] = door;
	Ref<DialogueResource> r = from_text(
			"node start {\n"
			"    a: before  #id:a-1\n"
			"    do Door.get_done_signal()\n"
			"    a: after  #id:a-2\n"
			"}\n");
	DialogueRunner *run = rig.runner;
	run->start(r, "start", rig.context);
	run->advance();
	CHECK(run->get_state_id() == DialogueRunner::STATE_WAITING);
	CHECK(run->is_active());
	run->advance(); // ignored while waiting
	CHECK(run->get_state_id() == DialogueRunner::STATE_WAITING);
	door->fire_done();
	CHECK(run->get_state_id() == DialogueRunner::STATE_LINE);
	CHECK(run->get_plain() == "after");
	// stop() while waiting leaves nothing behind that could wake it.
	run->advance();
	run->start(r, "start", rig.context);
	run->advance();
	run->stop();
	door->fire_done();
	CHECK_FALSE(run->is_active());
}

TEST_CASE("[Dialogue][Runner] mistakes are reported with a file and line, and the conversation goes on") {
	Rig rig;
	Ref<DialogueResource> r = from_text(
			"node start {\n"
			"    set Nobody.thing = 3\n"
			"    do 1 +\n"
			"    -> missing\n"
			"}\n",
			"res://dialogue/oops.talk");
	CHECK(rig.runner->start(r) == OK);
	CHECK(rig.sink->errors.size() >= 2);
	CHECK_FALSE(rig.runner->is_active());
	CHECK(rig.runner->get_finish_reason() == "error");
	Ref<DialogueResource> bad = from_text("node start {\n    ???\n}\n");
	CHECK(rig.runner->start(bad) == ERR_PARSE_ERROR);
}

TEST_CASE("[Dialogue][Runner] save and load: the place, the variables, what was said and what was chosen") {
	Rig rig;
	DialogueRunner *run = rig.runner;
	run->start(rig.marra, "start", rig.context);
	rig.next();
	rig.next();
	run->choose(1); // Not today. (once)
	CHECK(run->get_plain() == "Then it goes dark with me.");
	run->set_variable("mood", "grim");
	// The state goes through text, as a save file does.
	const Dictionary state = VariantUtilityFunctions::str_to_var(VariantUtilityFunctions::var_to_str(run->get_save_state()));

	Rig other;
	other.runner->set_save_state(state, other.marra, other.context);
	CHECK(other.runner->is_active());
	CHECK(other.runner->get_plain() == "Then it goes dark with me.");
	CHECK(other.runner->get_variable("mood") == "grim");
	other.next();
	CHECK(other.runner->get_plain() == "The lantern is failing.");
	other.next();
	other.next();
	CHECK(choice_texts(other.runner) == Vector<String>({ "I will.", "I can buy oil." })); // the spent choice is still spent

	// Saved at a choice: the same choices come back.
	Dictionary at_choice;
	{
		run->stop();
		run->start(rig.marra, "start", rig.context);
		rig.next();
		rig.next();
		at_choice = VariantUtilityFunctions::str_to_var(VariantUtilityFunctions::var_to_str(run->get_save_state()));
	}
	Rig third;
	third.runner->set_save_state(at_choice, third.marra, third.context);
	CHECK(third.runner->has_choices());
	CHECK(choice_texts(third.runner) == choice_texts(run));
	CHECK(third.runner->choose(0));
	CHECK(third.quest->values["lantern"] == "carried");

	// Not active: only the variables and memory come back.
	run->stop();
	const Dictionary idle = run->get_save_state();
	CHECK_FALSE(bool(idle["active"]));
	Rig fourth;
	CHECK(fourth.runner->set_save_state(idle) == OK);
	CHECK_FALSE(fourth.runner->is_active());
	CHECK(fourth.runner->get_variable("mood") == "grim");
}

TEST_CASE("[Dialogue][Runner] a save made from one file is refused when another file is passed with it") {
	Rig rig;
	rig.runner->start(rig.marra, "start", rig.context);
	rig.next();
	const Dictionary state = VariantUtilityFunctions::str_to_var(VariantUtilityFunctions::var_to_str(rig.runner->get_save_state()));
	CHECK(state["main"] == "res://dialogue/marra.talk");

	// Another file, with a node of the same name, so the saved place would fit it by number.
	Ref<DialogueResource> other_file = from_text(corpus_text("marra.talk"), "res://dialogue/not_marra.talk");
	Rig other;
	ERR_PRINT_OFF;
	CHECK(other.runner->set_save_state(state, other_file, other.context) == ERR_INVALID_DATA);
	CHECK_FALSE(other.runner->is_active());
	// A file made from text, with no path, is not the saved one either.
	CHECK(other.runner->set_save_state(state, from_text(corpus_text("marra.talk")), other.context) == ERR_INVALID_DATA);
	ERR_PRINT_ON;
	CHECK_FALSE(other.runner->is_active());

	// The same file, and no file at all (found from the state's path), still restore.
	Rig same;
	CHECK(same.runner->set_save_state(state, same.marra, same.context) == OK);
	CHECK(same.runner->is_active());
	CHECK(same.runner->get_plain() == rig.runner->get_plain());
	Dictionary res;
	res["marra"] = same.marra;
	Rig found;
	found.runner->set_resources(res);
	CHECK(found.runner->set_save_state(state, Ref<DialogueResource>(), found.context) == OK);
	CHECK(found.runner->get_plain() == rig.runner->get_plain());
}

TEST_CASE("[Dialogue][Runner] a line carries the speaker's other properties, for a template that draws a sprite") {
	Ref<DialogueResource> res = from_text(String("speaker marra \"Marra\" side:left portrait:res://a.png sprite:res://b.png sprite_afraid:res://c.png voice:low\n") +
			"node start {\n    marra (afraid): Hi.  #id:t-0001\n}\n");
	REQUIRE(res->is_valid());
	DialogueRunner *run = memnew(DialogueRunner);
	REQUIRE(run->start(res, "start", Variant()) == OK);
	const Dictionary line = run->get_line();
	CHECK(line["side"] == "left");
	CHECK(line["sprite"] == "res://b.png");
	CHECK(line["sprite_afraid"] == "res://c.png");
	CHECK(line["portrait"] == "res://a.png");
	CHECK(line["speaker_name"] == "Marra");
	CHECK_FALSE(line.has("name"));
	memdelete(run);
}

TEST_CASE("[Dialogue][Runner] stop() clears what the box shows, and the runner ignores input after it") {
	Rig rig;
	DialogueRunner *run = rig.runner;
	run->start(rig.marra, "start", rig.context);
	rig.next();
	rig.next();
	run->stop();
	CHECK_FALSE(run->is_active());
	CHECK(run->get_choices().is_empty());
	CHECK(run->get_plain() == "");
	CHECK(rig.sink->finished[rig.sink->finished.size() - 1] == "stopped");
	CHECK_FALSE(run->choose(0));
	run->advance(); // nothing to advance
	CHECK_FALSE(run->is_active());
}

TEST_CASE("[Dialogue][Runner] `changed` is emitted whenever what a bound box shows changes") {
	Rig rig;
	DialogueRunner *run = rig.runner;
	const int before = rig.sink->changes;
	run->start(rig.marra, "start", rig.context);
	CHECK(rig.sink->changes > before);
	const int at_line = rig.sink->changes;
	rig.next();
	CHECK(rig.sink->changes > at_line);
}

#ifdef MODULE_HTML_UI_ENABLED
TEST_CASE("[Dialogue][HtmlUI] an HtmlView bound to the runner shows the speaker, the text and the choices with no script") {
	Rig rig;
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(600, 400));
	view->set_model(Variant(rig.runner));
	view->load_html_string(
			"<body>"
			"<section id='box' bind:show='active'>"
			"<h1 id='who' bind:text='speaker'></h1>"
			"<p id='said' bind:html='html'></p>"
			"<ul><template bind:for='c in choices' bind:key='c.index'>"
			"<li class='c' bind:class.locked='c.locked' on:click='choose(c.index)'>{{ c.plain }}</li>"
			"</template></ul>"
			"<button id='next' on:click='advance()'>Next</button>"
			"</section></body>");
	view->update_now();
	CHECK(view->get_element_by_id("who")->get_text_content() == "");
	rig.runner->start(rig.marra, "start", rig.context);
	view->update_now();
	CHECK(view->get_element_by_id("who")->get_text_content() == "Marra");
	CHECK(view->get_element_by_id("said")->get_text_content() == "The lantern is failing.");
	view->get_element_by_id("next")->click(); // on:click="advance()" is a method of the runner
	view->update_now();
	CHECK(view->get_element_by_id("said")->get_text_content() == "Will you carry it?");
	view->get_element_by_id("next")->click();
	view->update_now();
	TypedArray<HtmlElement> rows = view->query_selector_all(".c");
	REQUIRE(rows.size() == 3);
	CHECK(Ref<HtmlElement>(rows[0])->get_text_content() == "I will.");
	CHECK(Ref<HtmlElement>(rows[2])->has_class("locked"));
	CHECK_FALSE(Ref<HtmlElement>(rows[0])->has_class("locked"));
	Ref<HtmlElement>(rows[0])->click(); // on:click="choose(c.index)"
	view->update_now();
	CHECK(view->get_element_by_id("said")->get_text_content() == "Then take it, and mind the wick.");
	CHECK(view->query_selector_all(".c").size() == 0);
	memdelete(view);
}
#endif

// ---------------------------------------------------------------------------------------------------------------------------
// The checker (task 758)

static Dictionary first_problem(const Ref<DialogueResource> &p_res, const String &p_code) {
	const Array problems = p_res->get_problems(false);
	for (int i = 0; i < problems.size(); i++) {
		if (String(Dictionary(problems[i])["code"]) == p_code) {
			return problems[i];
		}
	}
	return Dictionary();
}

TEST_CASE("[Dialogue][Checker] a jump to a node that is not there is an error at the jump, with its line and column") {
	Ref<DialogueResource> r = from_text(
			"speaker a \"A\"\n"
			"node start {\n"
			"    a: Hi.  #id:a-0001\n"
			"    -> keeper\n"
			"}\n");
	const Dictionary p = first_problem(r, "target.unknown");
	REQUIRE_FALSE(p.is_empty());
	CHECK(String(p["severity"]) == "error");
	CHECK(int(p["line"]) == 4);
	CHECK(int(p["column"]) == 5);
	CHECK(String(p["message"]).contains("`keeper`"));
	// Fixing it (the node exists) takes the error away: the test would pass on a checker that always complains if this were missing.
	Ref<DialogueResource> fixed = from_text(r->write() + "\nnode keeper {\n    a: Hello.  #id:a-0002\n}\n");
	CHECK(first_problem(fixed, "target.unknown").is_empty());
}

TEST_CASE("[Dialogue][Checker] a speaker nobody declared is a warning, and a declared one, or one in a cast file, is not") {
	Ref<DialogueResource> r = from_text(
			"speaker a \"A\"\n"
			"node start {\n"
			"    a: Hi.  #id:a-0001\n"
			"    ghost: Boo.  #id:a-0002\n"
			"}\n");
	const Dictionary p = first_problem(r, "speaker.undeclared");
	REQUIRE_FALSE(p.is_empty());
	CHECK(String(p["severity"]) == "warning");
	CHECK(int(p["line"]) == 4);
	CHECK(String(p["message"]).contains("`ghost`"));
	CHECK(count_problems(r, "warning", "speaker.undeclared") == 1); // only the one
	// A file that uses a cast file says nothing while it cannot read that file (the speaker may be in it).
	Ref<DialogueResource> cast = from_text("use cast \"res://nowhere.cast\"\nnode start {\n    ghost: Boo.  #id:a-0001\n}\n");
	CHECK(count_problems(cast, "warning", "speaker.undeclared") == 0);
	// Every corpus conversation that has its speakers in the file or in a cast file reads clean of this (marra uses lighthouse.cast, which a check with no provider cannot read).
	CHECK(count_problems(corpus("keeper_hall.talk"), "warning", "speaker.undeclared") == 0);
}

TEST_CASE("[Dialogue][Checker] two lines with one ID is an error at the second") {
	Ref<DialogueResource> r = from_text(
			"speaker a \"A\"\n"
			"node start {\n"
			"    a: One.  #id:a-0001\n"
			"    a: Two.  #id:a-0001\n"
			"    - Three.  #id:a-0001 {\n"
			"    }\n"
			"}\n");
	CHECK(count_problems(r, "error", "line.id_duplicate") == 2);
	const Dictionary p = first_problem(r, "line.id_duplicate");
	CHECK(int(p["line"]) == 4);
	CHECK(String(p["message"]).contains("line 3"));
	// Giving the second its own ID clears it.
	Ref<DialogueResource> fixed = from_text(
			"speaker a \"A\"\n"
			"node start {\n"
			"    a: One.  #id:a-0001\n"
			"    a: Two.  #id:a-0002\n"
			"}\n");
	CHECK(count_problems(fixed, "error", "line.id_duplicate") == 0);
}

TEST_CASE("[Dialogue][Checker] a node nothing leads to is information, not an error, and what a jump leads to counts") {
	Ref<DialogueResource> r = from_text(
			"speaker a \"A\"\n"
			"node start {\n"
			"    a: Hi.  #id:a-0001\n"
			"    -> middle\n"
			"}\n"
			"node middle {\n"
			"    a: Mid.  #id:a-0002\n"
			"    call tail\n"
			"}\n"
			"node tail {\n"
			"    a: End.  #id:a-0003\n"
			"}\n"
			"node lost {\n"
			"    a: Nobody comes here.  #id:a-0004\n"
			"}\n");
	const Array problems = r->get_problems(false);
	int found = 0;
	for (int i = 0; i < problems.size(); i++) {
		const Dictionary d = problems[i];
		if (String(d["code"]) == "node.unreachable") {
			found++;
			CHECK(String(d["severity"]) == "info");
			CHECK(String(d["message"]).contains("`lost`"));
			CHECK(int(d["line"]) == 13);
		}
	}
	CHECK(found == 1);
	CHECK(r->is_valid());
}

TEST_CASE("[Dialogue][Checker] an empty node is a warning and a choice that ends the conversation with nothing is information") {
	Ref<DialogueResource> r = from_text(
			"speaker a \"A\"\n"
			"node start {\n"
			"    a: Hi.  #id:a-0001\n"
			"    - Leave.  #id:a-0002 {\n"
			"    }\n"
			"    - Stay.  #id:a-0003 {\n"
			"        a: Good.  #id:a-0004\n"
			"    }\n"
			"}\n"
			"node empty {\n"
			"    // todo\n"
			"}\n");
	CHECK(count_problems(r, "warning", "node.empty") == 1);
	CHECK(int(first_problem(r, "node.empty")["line"]) == 10);
	CHECK(count_problems(r, "info", "choice.dead_end") == 1);
	CHECK(int(first_problem(r, "choice.dead_end")["line"]) == 4);
}

TEST_CASE("[Dialogue][Checker] --dialogue-check reads a folder, says file:line:column, and exits 1 on an error only") {
	const String dir = TestUtils::get_temp_path("dialogue_check");
	DirAccess::make_dir_recursive_absolute(dir);
	const String bad = dir.path_join("bad.talk");
	const String good = dir.path_join("good.talk");
	{
		Ref<FileAccess> f = FileAccess::open(bad, FileAccess::WRITE);
		f->store_string("speaker a \"A\"\nnode start {\n    a: Hi.  #id:a-0001\n    -> nowhere\n    b: Who?  #id:a-0002\n}\n");
		f = FileAccess::open(good, FileAccess::WRITE);
		f->store_string("speaker a \"A\"\nnode start {\n    a: Hi.  #id:g-0001\n}\n");
	}
	DialogueCheck::Options options;
	options.paths.push_back(dir);
	int files = 0;
	const Vector<DialogueCheck::Problem> problems = DialogueCheck::check(options, &files);
	CHECK(files == 2);
	CHECK(DialogueCheck::count_severity(problems, "error") == 1);
	CHECK(DialogueCheck::count_severity(problems, "warning") == 1); // the speaker `b`
	const String text = DialogueCheck::format_text(problems, files);
	CHECK(text.contains("bad.talk:4:5: error: There is no node or pool called `nowhere` in this file. [target.unknown]"));
	CHECK_FALSE(text.contains("good.talk:"));
	// The exit codes: an error fails; a warning fails only with --strict; the clean file passes.
	List<String> args;
	args.push_back("--dialogue-check");
	args.push_back(bad);
	CHECK(DialogueCheck::run(args) == 1);
	List<String> clean;
	clean.push_back("--dialogue-check");
	clean.push_back(good);
	CHECK(DialogueCheck::run(clean) == 0);
	Ref<FileAccess> f = FileAccess::open(good, FileAccess::WRITE);
	f->store_string("speaker a \"A\"\nnode start {\n    a: Hi.  #id:g-0001\n    b: Who?  #id:g-0002\n}\n");
	f.unref();
	CHECK(DialogueCheck::run(clean) == 0);
	clean.push_back("--strict");
	CHECK(DialogueCheck::run(clean) == 1);
}

TEST_CASE("[Dialogue][Layout] write_numbered gives every statement the line it is written on") {
	Ref<DialogueResource> r = from_text("");
	r->add_speaker("a", "A");
	const int n = r->add_node("start");
	r->add_line(n, "a", "One.");
	const int choice = r->add_choice(n, "Yes.");
	r->add_line(choice, "a", "Two.");
	const String text = r->get_source();
	const Vector<String> lines = text.split("\n");
	const Tree &tree = r->get_tree();
	for (const KeyValue<int, Stmt *> &kv : tree.index) {
		const Stmt *s = kv.value;
		if (s->type == ST_CHOICES) {
			continue;
		}
		REQUIRE(s->line >= 1);
		REQUIRE(s->line <= lines.size());
		const String written = lines[s->line - 1].strip_edges();
		switch (s->type) {
			case ST_NODE:
				CHECK(written.begins_with("node start"));
				break;
			case ST_SPEAKER:
				CHECK(written.begins_with("speaker a"));
				break;
			case ST_CHOICE:
				CHECK(written.begins_with("- Yes."));
				break;
			case ST_LINE:
				CHECK((written.contains("One.") || written.contains("Two.")));
				CHECK(s->column == (s->parent->type == ST_NODE ? 5 : 9));
				break;
			default:
				break;
		}
	}
}

TEST_CASE("[Dialogue][Layout] nodes are put in columns from `start`, one below another, and a node that has a position keeps it") {
	Ref<DialogueResource> r = from_text(
			"speaker a \"A\"\n"
			"node start {\n    a: Hi.  #id:a-0001\n    -> b\n    -> c\n}\n"
			"node b {\n    a: B.  #id:a-0002\n    -> d\n}\n"
			"node c {\n    a: C.  #id:a-0003\n    -> d\n}\n"
			"node d {\n    a: D.  #id:a-0004\n}\n"
			"node loose {\n    a: Alone.  #id:a-0005\n}\n");
	HashMap<String, Vector2> sizes;
	const Vector<Tree::LayoutEntry> all = r->get_tree().compute_layout(sizes, true);
	REQUIRE(all.size() == 5);
	HashMap<String, Vector2> at;
	for (const Tree::LayoutEntry &e : all) {
		at[e.name] = Vector2(e.x, e.y);
	}
	CHECK(at["start"].x < at["b"].x);
	CHECK(at["b"].x == at["c"].x);
	CHECK(at["b"].y != at["c"].y);
	CHECK(at["b"].x < at["d"].x);
	CHECK(at["loose"].x == at["start"].x); // nothing reaches it: it starts a column of its own
	CHECK(at["loose"].y > at["start"].y);
	// No two overlap (default size 320x180 with the gaps).
	for (const Tree::LayoutEntry &e1 : all) {
		for (const Tree::LayoutEntry &e2 : all) {
			if (e1.name != e2.name) {
				CHECK((Math::abs(e1.x - e2.x) >= 320 || Math::abs(e1.y - e2.y) >= 180));
			}
		}
	}
	// With a position in the file only the others are placed, below it.
	r->set_node_position("start", Vector2(10, 20));
	const Vector<Tree::LayoutEntry> rest = r->get_tree().compute_layout(sizes, false);
	CHECK(rest.size() == 4);
	for (const Tree::LayoutEntry &e : rest) {
		CHECK(e.name != "start");
		CHECK(e.y > 20);
	}
}

} // namespace TestDialogue
