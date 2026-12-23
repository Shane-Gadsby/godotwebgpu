/**************************************************************************/
/*  test_dialogue_graph.h                                                 */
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

#ifdef TOOLS_ENABLED

#include "core/os/os.h"
#include "scene/gui/check_box.h"
#include "scene/gui/graph_node.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/spin_box.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/dialogue/dialogue_resource.h"
#include "modules/dialogue/editor/dialogue_graph_view.h"
#include "modules/dialogue/editor/dialogue_preview.h"

// The graph editor (task 758) with no text anywhere: a conversation is built, wired, edited and taken apart through the graph's own
// operations (the ones its widgets call), and what it writes reads back as the same tree. The text and the graph are one file.

namespace TestDialogueGraph {

using namespace DialogueTalk;

struct Edits : public Object {
	GDCLASS(Edits, Object);

public:
	Vector<String> labels;
	Vector<String> before;
	Vector<String> afters;
	void on_edited(const String &p_label, const String &p_before, const String &p_after, int p_kind) {
		labels.push_back(p_label);
		before.push_back(p_before);
		afters.push_back(p_after);
	}
};

static DialogueGraphView *make_view(const Ref<DialogueResource> &p_res) {
	DialogueGraphView *view = memnew(DialogueGraphView);
	view->set_size(Size2(1200, 800));
	view->set_resource(p_res);
	return view;
}

static bool same_tree(const Ref<DialogueResource> &p_a) {
	// What the graph holds writes to text, and the text reads back as the tree it came from.
	Ref<DialogueResource> b;
	b.instantiate();
	b->set_source(const_cast<DialogueResource *>(p_a.ptr())->get_source());
	return b->get_tree().equals(p_a->get_tree()) && b->write() == p_a->write();
}

static String generated_conversation(int p_nodes) {
	// A chain with branches: node n jumps to n+1 and (every third) to n+7, so the wires cross.
	String t = "speaker a \"A\"\nspeaker b \"B\"\n\n";
	for (int i = 0; i < p_nodes; i++) {
		const String name = i == 0 ? String("start") : "n" + itos(i);
		t += "node " + name + " {\n";
		t += "    a: Line one of " + name + ".  #id:g-" + itos(i * 4 + 1).lpad(4, "0") + "\n";
		t += "    b (calm): Line two of {Quest.count}.  #id:g-" + itos(i * 4 + 2).lpad(4, "0") + "\n";
		t += "    - Go on.  #id:g-" + itos(i * 4 + 3).lpad(4, "0") + " {\n";
		t += "        set Quest.count += 1\n";
		t += "        -> " + (i + 1 < p_nodes ? "n" + itos(i + 1) : String("END")) + "\n";
		t += "    }\n";
		t += "    - Skip.  #id:g-" + itos(i * 4 + 4).lpad(4, "0") + " {\n";
		t += "        -> " + (i % 3 == 0 && i + 7 < p_nodes ? "n" + itos(i + 7) : String("END")) + "\n";
		t += "    }\n";
		t += "}\n\n";
	}
	return t;
}

TEST_CASE("[SceneTree][Dialogue][EditorTools][Graph] a whole conversation is built from the graph alone, and it is the file a writer would have typed") {
	Ref<DialogueResource> r;
	r.instantiate();
	DialogueGraphView *view = make_view(r);
	Edits *edits = memnew(Edits);
	view->connect("edited", callable_mp(edits, &Edits::on_edited));

	// Speakers and a cast file.
	CHECK(view->op_add_speaker("marra", "Marra", Dictionary({ { "color", "#e6b450" } })) > 0);
	CHECK(view->op_add_speaker("sven", "Sven") > 0);
	CHECK(view->op_add_speaker("not valid", "x") == 0); // a speaker's id is an identifier
	CHECK(view->op_add_cast("res://dialogue/crew.cast") > 0);

	// Nodes: the first has a line already; the second has a guard.
	const int start = view->op_add_node("start", Vector2(0, 0), false, false);
	const int keeper = view->op_add_node("keeper", Vector2(500, 0));
	REQUIRE(start > 0);
	REQUIRE(keeper > 0);
	CHECK(view->op_set_guard(keeper, "Quest.met_keeper"));
	CHECK(view->op_add_node("not a name") == 0);

	// Statements of every kind, in a node: line, choice with a body, if / else, set, do, cue, call, comment, jump.
	const int cue = view->op_add("cue", start, 0, 0);
	const int line = view->op_add("line", start, 0, -1);
	REQUIRE(cue > 0);
	REQUIRE(line > 0);
	Dictionary say;
	say["speaker"] = "marra";
	say["mood"] = "tired";
	say["text"] = "The lantern is failing.";
	CHECK(view->op_update(line, say));
	Dictionary cue_spec;
	cue_spec["name"] = "camera";
	Array cue_args;
	cue_args.push_back("close_up");
	cue_args.push_back("marra");
	cue_spec["args"] = cue_args;
	CHECK(view->op_update(cue, cue_spec));
	const int yes = view->op_add("choice", start, 0, -1);
	const int no = view->op_add("choice", start, 0, -1);
	const int locked = view->op_add("choice", start, 0, -1);
	const int fallback = view->op_add("choice", start, 0, -1);
	REQUIRE(yes > 0);
	REQUIRE(no > 0);
	REQUIRE(locked > 0);
	REQUIRE(fallback > 0);
	Dictionary c1;
	c1["text"] = "I will.";
	CHECK(view->op_update(yes, c1));
	Dictionary c2;
	c2["text"] = "Not today.";
	c2["once"] = true;
	CHECK(view->op_update(no, c2));
	Dictionary c3;
	c3["text"] = "I can buy oil.";
	c3["cond"] = "Player.coins >= 3";
	c3["locked"] = true;
	c3["locked_reason"] = "Costs 3 coins";
	CHECK(view->op_update(locked, c3));
	Dictionary c4;
	c4["text"] = "";
	c4["fallback"] = true;
	CHECK(view->op_update(fallback, c4));
	// Inside a choice: set, do, a line, and a jump to END.
	const int set = view->op_add("set", yes, 0, -1);
	const int dom = view->op_add("do", yes, 0, -1);
	Dictionary set_spec;
	set_spec["name"] = "Quest.lantern";
	set_spec["op"] = "=";
	set_spec["expr"] = "\"carried\"";
	CHECK(view->op_update(set, set_spec));
	Dictionary do_spec;
	do_spec["expr"] = "Lighthouse.dim_lamp()";
	CHECK(view->op_update(dom, do_spec));
	const int reply = view->op_add("line", yes, 0, -1);
	Dictionary reply_spec;
	reply_spec["text"] = "Then take it, [b]and mind the wick[/b].";
	CHECK(view->op_update(reply, reply_spec));
	const int end = view->op_add("jump", yes, 0, -1);
	CHECK(end > 0);
	// An if with an else, each with a line, and a comment.
	const int branch = view->op_add("if", no, 0, -1);
	REQUIRE(branch > 0);
	Dictionary cond;
	cond["expr"] = "Player.coins > 10";
	CHECK(view->op_update(branch, cond));
	CHECK(view->op_add("line", branch, 0, -1) > 0);
	CHECK(view->op_add_else(branch) > 0);
	CHECK(view->op_add("comment", no, 0, 0) > 0);
	// A jump back, wired by dragging a wire: a connection request from the jump's port to the node's input.
	const int back = view->op_add("jump", no, 0, -1);
	REQUIRE(back > 0);
	CHECK(view->op_set_target(back, "start"));
	CHECK(view->op_add("call", keeper, 0, -1) > 0);

	// A pool.
	const int pool = view->op_add_node("marra_greeting", Vector2(500, 300), true);
	CHECK(pool > 0);
	CHECK(view->op_add("line", pool, 0, -1) > 0);

	// Line IDs, then the file.
	CHECK(view->op_add_line_ids() > 0);
	CHECK(edits->labels.size() > 20); // each operation was one edit, and said so
	const String written = r->get_source();
	CHECK(written.contains("node keeper  when Quest.met_keeper {"));
	CHECK(written.contains("- I can buy oil.  [if Player.coins >= 3] [locked \"Costs 3 coins\"]"));
	CHECK(written.contains("pool marra_greeting {"));
	CHECK(written.contains("//@layout keeper 500 0"));
	CHECK(r->is_valid());
	CHECK(same_tree(r));
	// The checker agrees it is a fine file: no errors.
	const Array problems = r->get_problems(false);
	for (int i = 0; i < problems.size(); i++) {
		CHECK(String(Dictionary(problems[i])["severity"]) != "error");
	}
	// It plays: the same runner a game uses reads what the graph wrote.
	DialogueRunner *runner = memnew(DialogueRunner);
	CHECK(runner->start(r, "start") == OK);
	CHECK(runner->get_speaker() == "Marra");
	CHECK(runner->get_plain() == "The lantern is failing.");
	memdelete(runner);
	memdelete(view);
	memdelete(edits);
}

TEST_CASE("[SceneTree][Dialogue][EditorTools][Graph] rows move, extract, rename and delete with their jumps, and every edit says what the text was and became") {
	Ref<DialogueResource> r;
	r.instantiate();
	r->set_source(
			"speaker a \"A\"\n"
			"node start {\n"
			"    a: One.  #id:a-0001\n"
			"    a: Two.  #id:a-0002\n"
			"    a: Three.  #id:a-0003\n"
			"    -> END\n"
			"}\n");
	DialogueGraphView *view = make_view(r);
	Edits *edits = memnew(Edits);
	view->connect("edited", callable_mp(edits, &Edits::on_edited));
	const String original = r->get_source();
	const PackedInt32Array kids = r->get_children_ids(r->find_node_id("start"));
	REQUIRE(kids.size() == 4);

	// Move down, then up: back to where it was.
	CHECK(view->op_move_by(kids[0], 1));
	CHECK(Dictionary(r->get_statement(r->get_children_ids(r->find_node_id("start"))[1]))["text"] == "One.");
	CHECK(view->op_move_by(kids[0], -1));
	CHECK(r->get_source() == original);
	CHECK_FALSE(view->op_move_by(kids[0], -1)); // already first: nothing happens, no edit
	CHECK(edits->labels.size() == 2);

	// Extract "Two." and what follows (the other line and the jump) into a node: a jump to it stays behind.
	const int made = view->op_extract(kids[1], -1, "scene_two");
	REQUIRE(made > 0);
	CHECK(r->has_node("scene_two"));
	const String after = r->get_source();
	CHECK(after.contains("-> scene_two"));
	CHECK(Dictionary(r->get_statement(r->get_children_ids(r->find_node_id("start"))[1]))["target"] == "scene_two");
	CHECK(r->get_children_ids(r->find_node_id("scene_two")).size() == 3);
	CHECK(same_tree(r));

	// Rename: every jump follows.
	CHECK(view->op_rename_node("scene_two", "later"));
	CHECK(after.contains("scene_two"));
	CHECK(r->get_source().contains("-> later"));
	CHECK_FALSE(r->get_source().contains("scene_two"));
	CHECK_FALSE(view->op_rename_node("later", "not a name"));

	// Delete a node: it and its position are gone, and the checker says the jump has nowhere to go.
	view->op_set_position("later", Vector2(40, 60));
	CHECK(r->has_node_position("later"));
	CHECK(view->op_delete_node(r->find_node_id("later")));
	CHECK_FALSE(r->has_node("later"));
	CHECK_FALSE(r->has_node_position("later"));
	int unknown = 0;
	const Array problems = r->get_problems(false);
	for (int i = 0; i < problems.size(); i++) {
		unknown += String(Dictionary(problems[i])["code"]) == "target.unknown";
	}
	CHECK(unknown == 1);

	// Every edit carries the text before and after, and each "before" is the previous "after": undo is a chain of texts.
	REQUIRE(edits->labels.size() >= 5);
	CHECK(edits->before[0] == original);
	for (int i = 1; i < edits->labels.size(); i++) {
		CHECK(edits->before[i] == edits->afters[i - 1]);
	}
	// Applying the first "before" to the graph gives the first file again, as a tree.
	view->set_text(edits->before[0]);
	CHECK(r->write() == original);
	CHECK(view->get_entry_keys() == Vector<String>({ "start" }));
	memdelete(view);
	memdelete(edits);
}

TEST_CASE("[SceneTree][Dialogue][EditorTools][Graph] a file read as text shows as nodes, rows and wires, and an edit of the text leaves the untouched nodes alone") {
	Ref<DialogueResource> r;
	r.instantiate();
	r->set_path_cache("res://dialogue/marra.talk");
	r->set_source(FileAccess::get_file_as_string("modules/dialogue/examples/marra.talk"));
	DialogueGraphView *view = make_view(r);
	const Vector<String> keys = view->get_entry_keys();
	REQUIRE(keys.size() >= 3);
	CHECK(keys[0] == "start");
	CHECK(view->get_graph_node("start") != nullptr);
	CHECK(view->get_cast_node() != nullptr); // the cast and speakers
	// One wire for each jump or call that names a node of the file.
	int expected_wires = 0;
	for (const Stmt *s : r->get_tree().find_all(ST_JUMP)) {
		String file, node;
		split_target(s->target, file, node);
		expected_wires += file.is_empty() && r->has_node(node);
	}
	for (const Stmt *s : r->get_tree().find_all(ST_CALL)) {
		String file, node;
		split_target(s->target, file, node);
		expected_wires += file.is_empty() && r->has_node(node);
	}
	CHECK(view->get_connection_total() == expected_wires);
	CHECK(view->get_connection_total() >= 1);

	GraphNode *start_before = view->get_graph_node("start");
	GraphNode *keeper_before = view->get_graph_node("keeper");
	REQUIRE(keeper_before != nullptr);
	const int controls_before = view->get_control_count();
	// The text changes in one node only (a typo mended): the other node is the very same control.
	String text = r->get_source();
	text = text.replace("I told you.", "I told you already.");
	view->set_text(text);
	CHECK(view->get_graph_node("start") == start_before);
	CHECK(view->get_graph_node("keeper") == keeper_before);
	CHECK(view->get_control_count() == controls_before);
	// A node added in the text appears; a node removed in the text goes.
	view->set_text(text + "\nnode extra {\n    marra: More.  #id:mar-0099\n}\n");
	CHECK(view->get_graph_node("extra") != nullptr);
	CHECK(view->get_graph_node("start") == start_before);
	view->set_text(text);
	CHECK(view->get_graph_node("extra") == nullptr);
	memdelete(view);
}

TEST_CASE("[SceneTree][Dialogue][EditorTools][Graph] a wire dragged in the graph sets the jump's target, and one dragged off puts END back") {
	Ref<DialogueResource> r;
	r.instantiate();
	r->set_source(
			"speaker a \"A\"\n"
			"node start {\n"
			"    a: Hi.  #id:a-0001\n"
			"    -> END\n"
			"}\n"
			"node other {\n"
			"    a: There.  #id:a-0002\n"
			"}\n");
	DialogueGraphView *view = make_view(r);
	GraphNode *from = view->get_graph_node("start");
	GraphNode *to = view->get_graph_node("other");
	REQUIRE(from != nullptr);
	REQUIRE(to != nullptr);
	CHECK(view->get_connection_total() == 0);
	view->emit_signal("connection_request", from->get_name(), 0, to->get_name(), 0);
	const PackedInt32Array kids = r->get_children_ids(r->find_node_id("start"));
	CHECK(Dictionary(r->get_statement(kids[1]))["target"] == "other");
	CHECK(view->get_connection_total() == 1);
	view->emit_signal("disconnection_request", from->get_name(), 0, to->get_name(), 0);
	CHECK(Dictionary(r->get_statement(r->get_children_ids(r->find_node_id("start"))[1]))["target"] == "END");
	CHECK(view->get_connection_total() == 0);
	memdelete(view);
}

TEST_CASE("[SceneTree][Dialogue][EditorTools][Graph] typing in a node's field is an edit, a bad value is refused, and the node keeps its widgets") {
	Ref<DialogueResource> r;
	r.instantiate();
	r->set_source(
			"speaker a \"A\"\n"
			"node start {\n"
			"    a: Hi.  #id:a-0001\n"
			"}\n");
	DialogueGraphView *view = make_view(r);
	Edits *edits = memnew(Edits);
	view->connect("edited", callable_mp(edits, &Edits::on_edited));
	GraphNode *node = view->get_graph_node("start");
	REQUIRE(node != nullptr);
	// The first row's text field: the last LineEdit of the line's row.
	Control *row = Object::cast_to<Control>(node->get_child(1, false));
	REQUIRE(row != nullptr);
	LineEdit *text = nullptr;
	for (int i = 0; i < row->get_child_count(); i++) {
		LineEdit *le = Object::cast_to<LineEdit>(row->get_child(i));
		if (le) {
			text = le;
		}
	}
	REQUIRE(text != nullptr);
	text->set_text("Hello there.");
	text->emit_signal("text_submitted", String("Hello there."));
	CHECK(Dictionary(r->get_statement(r->get_children_ids(r->find_node_id("start"))[0]))["text"] == "Hello there.");
	CHECK(edits->labels.size() == 1);
	CHECK(view->get_graph_node("start") == node); // not made again: the field keeps its focus
	CHECK(Object::cast_to<Control>(node->get_child(1, false)) == row);
	// Committing the same text again is no edit.
	text->emit_signal("text_submitted", String("Hello there."));
	CHECK(edits->labels.size() == 1);
	// The title field renames the node.
	LineEdit *name = Object::cast_to<LineEdit>(Object::cast_to<Control>(node->get_child(0, false))->get_child(0));
	REQUIRE(name != nullptr);
	name->set_text("not a name");
	name->emit_signal("text_submitted", String("not a name"));
	CHECK(r->has_node("start"));
	CHECK(edits->labels.size() == 1);
	name->set_text("opening");
	name->emit_signal("text_submitted", String("opening"));
	CHECK(r->has_node("opening"));
	CHECK_FALSE(r->has_node("start"));
	memdelete(view);
	memdelete(edits);
}

TEST_CASE("[SceneTree][Dialogue][EditorTools][Graph] 300 nodes: what the graph holds, counted") {
	Ref<DialogueResource> r;
	r.instantiate();
	const String text = generated_conversation(300);
	r->set_source(text);
	REQUIRE(r->is_valid());
	CHECK(r->get_node_names().size() == 300);
	const uint64_t before = OS::get_singleton()->get_ticks_usec();
	DialogueGraphView *view = make_view(r);
	const uint64_t built = OS::get_singleton()->get_ticks_usec() - before;
	CHECK(view->get_entry_keys().size() == 300);
	const int controls = view->get_control_count();
	const int wires = view->get_connection_total();
	// Counts, not a timing claim: how many controls and wires GraphEdit has to draw each frame at this size.
	print_line(vformat("dialogue graph, 300 nodes: %d controls (%d a node), %d wires, built in %d ms on this machine (not a benchmark)", controls, controls / 300, wires, int(built / 1000)));
	CHECK(controls > 300 * 8);
	// One wire for each jump that names a node: 299 "Go on" jumps and 98 "Skip" jumps (every third node, while n+7 exists); the rest end.
	CHECK(wires == 299 + 98);
	memdelete(view);
}

TEST_CASE("[SceneTree][Dialogue][EditorTools][Graph] a bark pool and its rules are made from the graph alone, and they are the text a writer would type") {
	Ref<DialogueResource> r;
	r.instantiate();
	DialogueGraphView *view = make_view(r);
	SceneTree::get_singleton()->get_root()->add_child(view); // the details dialog pops up, which needs a tree
	CHECK(view->op_add_speaker("guard", "Guard") > 0);
	const int pool = view->op_add_node("crowd", Vector2(0, 0), true);
	REQUIRE(pool > 0);
	const int l1 = view->op_add("line", pool, 0, -1);
	const int l2 = view->op_add("line", pool, 0, -1);
	REQUIRE((l1 > 0 && l2 > 0));
	CHECK(view->op_update(l1, Dictionary({ { "speaker", "guard" }, { "text", "Stop right there!" } })));
	CHECK(view->op_update(l2, Dictionary({ { "speaker", "guard" }, { "text", "Move along." } })));

	// The pool's rules, as the "Bark rules..." dialog sets them.
	view->open_details(pool);
	Object::cast_to<SpinBox>(view->get_detail_field("cooldown"))->set_value(20);
	Object::cast_to<SpinBox>(view->get_detail_field("actor_cooldown"))->set_value(8);
	Object::cast_to<CheckBox>(view->get_detail_field("priority_on"))->set_pressed(true);
	Object::cast_to<SpinBox>(view->get_detail_field("priority"))->set_value(1);
	Object::cast_to<CheckBox>(view->get_detail_field("interrupt"))->set_pressed(true);
	CHECK_FALSE(Object::cast_to<SpinBox>(view->get_detail_field("weight"))->is_editable()); // a pool has no weight of its own
	view->confirm_details();

	// A line's.
	view->open_details(l1);
	Object::cast_to<LineEdit>(view->get_detail_field("cond"))->set_text("Alert.level > 1 and Player.armed");
	Object::cast_to<SpinBox>(view->get_detail_field("cooldown"))->set_value(3);
	Object::cast_to<SpinBox>(view->get_detail_field("actor_cooldown"))->set_value(1.5);
	Object::cast_to<CheckBox>(view->get_detail_field("priority_on"))->set_pressed(true);
	Object::cast_to<SpinBox>(view->get_detail_field("priority"))->set_value(3);
	Object::cast_to<SpinBox>(view->get_detail_field("weight"))->set_value(2.5);
	Object::cast_to<CheckBox>(view->get_detail_field("hold"))->set_pressed(true);
	view->confirm_details();

	CHECK(view->op_add_line_ids() > 0);
	const String written = r->get_source();
	CHECK(written.contains("pool crowd  [cooldown 20s] [actor_cooldown 8s] [priority 1] [interrupt] {"));
	CHECK(written.contains("guard: Stop right there!  [if Alert.level > 1 and Player.armed] [cooldown 3s] [actor_cooldown 1.5s] [priority 3] [weight 2.5] [hold]  #id:"));
	CHECK(written.contains("guard: Move along.  #id:")); // a line with no rules has none written
	CHECK(r->is_valid());
	CHECK(same_tree(r));

	// Opened again, the dialog shows what the text holds; "Set" off takes the priority away.
	view->open_details(l1);
	CHECK(Object::cast_to<CheckBox>(view->get_detail_field("priority_on"))->is_pressed());
	CHECK(Object::cast_to<SpinBox>(view->get_detail_field("priority"))->get_value() == 3);
	Object::cast_to<CheckBox>(view->get_detail_field("priority_on"))->set_pressed(false);
	view->confirm_details();
	CHECK_FALSE(r->get_source().contains("[priority 3]"));
	CHECK(same_tree(r));
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
}

} // namespace TestDialogueGraph

#endif // TOOLS_ENABLED
