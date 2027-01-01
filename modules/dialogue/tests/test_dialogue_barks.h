/**************************************************************************/
/*  test_dialogue_barks.h                                                 */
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

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/node_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/dialogue/dialogue_actor.h"
#include "modules/dialogue/dialogue_barks.h"
#include "modules/dialogue/dialogue_resource.h"
#include "modules/dialogue/dialogue_runner.h"
#include "modules/dialogue/dialogue_tree.h"
#include "modules/dialogue/tests/test_dialogue.h"

// Barks (task 760): pools the game triggers. Specificity, priority, cooldowns, interruption, the "why not" trace, actors, and the
// writer and the graph in step with the new modifiers.

namespace TestDialogueBarks {

using namespace DialogueTalk;
using TestDialogue::bag;
using TestDialogue::from_text;
using TestDialogue::TestBag;

// Collects what the barks announce.
class Heard : public Object {
	GDCLASS(Heard, Object);

public:
	Vector<String> started;
	Vector<String> finished;
	Vector<String> blocked;
	void on_started(Object *p_actor, const Dictionary &p_line) { started.push_back(String(p_line.get("id", ""))); }
	void on_finished(Object *p_actor, const Dictionary &p_line, bool p_interrupted) { finished.push_back(String(p_line.get("id", "")) + (p_interrupted ? "!" : "")); }
	void on_blocked(const String &p_concept, const String &p_reason) { blocked.push_back(p_concept + ":" + p_reason); }
};

// The singleton, emptied before and after, with no host node (a test ticks the clock itself).
struct Rig {
	DialogueBarks *barks = nullptr;
	Heard *heard = nullptr;
	Ref<TestBag> clock_bag;
	Ref<TestBag> weather;

	Rig() {
		TestDialogue::register_test_classes();
		barks = DialogueBarks::get_singleton();
		REQUIRE(barks != nullptr);
		barks->set_host_enabled(false);
		barks->clear_resources();
		barks->reset();
		barks->set_enabled(true);
		barks->set_default_context(Variant());
		barks->set_seed(11);
		heard = memnew(Heard);
		barks->connect("bark_started", callable_mp(heard, &Heard::on_started));
		barks->connect("bark_finished", callable_mp(heard, &Heard::on_finished));
		barks->connect("bark_blocked", callable_mp(heard, &Heard::on_blocked));
		clock_bag = bag(Dictionary({ { "hour", 9 } }));
		weather = bag(Dictionary({ { "raining", false } }));
	}
	~Rig() {
		barks->clear_resources();
		barks->reset();
		barks->disconnect("bark_started", callable_mp(heard, &Heard::on_started));
		barks->disconnect("bark_finished", callable_mp(heard, &Heard::on_finished));
		barks->disconnect("bark_blocked", callable_mp(heard, &Heard::on_blocked));
		memdelete(heard);
		// Its runner is a node: left behind, it shows in Node.print_orphan_nodes() of later tests (task 811).
		barks->release_runner();
	}
	Dictionary facts() const {
		return Dictionary({ { "Clock", clock_bag }, { "Weather", weather } });
	}
	Ref<DialogueResource> add(const String &p_text, const String &p_name = "bark_test") {
		Ref<DialogueResource> r = from_text(p_text, "res://" + p_name + ".talk");
		REQUIRE(r->is_valid());
		barks->add_resource(r);
		return r;
	}
};

static String said_id(const Dictionary &p_result) {
	return Dictionary(p_result["line"]).get("id", "");
}

static DialogueActor *make_actor(const String &p_name, const String &p_speaker) {
	DialogueActor *a = memnew(DialogueActor);
	a->set_name(p_name);
	a->set_speaker_id(p_speaker);
	a->set_bubble_mode(DialogueActor::BUBBLE_NONE);
	DialogueBarks::get_singleton()->register_actor(a);
	return a;
}

static void drop_actor(DialogueActor *p_actor) {
	DialogueBarks::get_singleton()->unregister_actor(p_actor);
	memdelete(p_actor);
}

static const char *GREET = "speaker dockhand \"Dockhand\" color:#7fb3d5\n"
						   "speaker skipper \"Skipper\"\n"
						   "pool greet {\n"
						   "    dockhand: Morning.  [if Clock.hour < 12]  #id:t-0001\n"
						   "    dockhand: Fine morning for the cranes.  [if Clock.hour < 12 and Weather.raining == false]  #id:t-0002\n"
						   "    dockhand: Hello.  #id:t-0003\n"
						   "    skipper: Oi.  #id:t-0004\n"
						   "}\n";

// ---------------------------------------------------------------------------------------------------------------------------
// The text: the new modifiers, in both directions

TEST_CASE("[Dialogue][Barks] the bark modifiers read, write and read back, on a pool and on its lines") {
	const String text =
			"speaker guard \"Guard\"\n"
			"pool alarm  [cooldown 20s] [actor_cooldown 8s] [priority 5] [interrupt] {\n"
			"    guard: Stop right there!  [cooldown 3s] [actor_cooldown 1.5s] [priority -2] [weight 2.5] [hold]  #id:g-0001\n"
			"    guard: Hey.  [if Alert.level > 1 and Player.armed]  #id:g-0002\n"
			"}\n";
	Ref<DialogueResource> r = from_text(text);
	CHECK(r->is_valid());
	const Stmt *pool = r->get_tree().find_top(ST_POOL, "alarm");
	REQUIRE(pool != nullptr);
	CHECK(Math::is_equal_approx(pool->cooldown, 20.0));
	CHECK(Math::is_equal_approx(pool->actor_cooldown, 8.0));
	CHECK((pool->has_priority && pool->priority == 5));
	CHECK(pool->interrupt);
	CHECK_FALSE(pool->hold);
	const Stmt *l = pool->blocks[0][0];
	CHECK(Math::is_equal_approx(l->actor_cooldown, 1.5));
	CHECK((l->has_priority && l->priority == -2));
	CHECK(Math::is_equal_approx(l->weight, 2.5));
	CHECK(l->hold);
	CHECK(r->write() == text); // the writer is the parser's inverse, in a fixed order
	Ref<DialogueResource> again = from_text(r->write());
	CHECK(again->get_tree().equals(r->get_tree()));
	// A line with no modifiers has none: the defaults are not written.
	const Stmt *plain = pool->blocks[0][1];
	CHECK_FALSE(plain->has_priority);
	CHECK(Math::is_equal_approx(plain->weight, 1.0));
	// Bad values are errors the parser says, not silently dropped.
	Ref<DialogueResource> bad = from_text("pool p {\n    a: x  [priority high]  #id:a-1\n    a: y  [weight 0]  #id:a-2\n    a: z  [actor_cooldown soon]  #id:a-3\n}\n");
	const Array problems = bad->get_problems(false);
	PackedStringArray codes;
	for (int i = 0; i < problems.size(); i++) {
		codes.push_back(Dictionary(problems[i])["code"]);
	}
	CHECK(codes.has("parse.priority"));
	CHECK(codes.has("parse.weight"));
	CHECK(codes.has("parse.cooldown"));
}

TEST_CASE("[Dialogue][Barks] a condition splits into its `and` parts, and an `or` keeps it whole") {
	CHECK(split_conditions("").is_empty());
	CHECK(split_conditions("Quest.met") == Vector<String>({ "Quest.met" }));
	CHECK(split_conditions("a > 1 and b == \"x and y\" && c") == Vector<String>({ "a > 1", "b == \"x and y\"", "c" }));
	CHECK(split_conditions("f(a and b) and c") == Vector<String>({ "f(a and b)", "c" }));
	CHECK(split_conditions("a and b or c") == Vector<String>({ "a and b or c" })); // `or` binds looser: not a list of musts
	CHECK(split_conditions("brand and android") == Vector<String>({ "brand", "android" }));
	CHECK(split_conditions("candy") == Vector<String>({ "candy" }));
}

TEST_CASE("[Dialogue][Barks] the checker says where a bark rule means nothing, and what a pool never runs") {
	Ref<DialogueResource> r = from_text(
			"speaker a \"A\"\n"
			"node start {\n"
			"    a: Hi.  [priority 2]  #id:a-1\n"
			"    - Yes.  [hold]  #id:a-2 {\n"
			"        -> END\n"
			"    }\n"
			"}\n"
			"pool p [priority 1] {\n"
			"    a: Fine.  [weight 2]  #id:a-3\n"
			"    cue camera shake\n"
			"}\n");
	const Array problems = r->get_problems(false);
	int misplaced = 0;
	int stray = 0;
	for (int i = 0; i < problems.size(); i++) {
		const Dictionary d = problems[i];
		misplaced += String(d["code"]) == "bark.misplaced" ? 1 : 0;
		stray += String(d["code"]) == "pool.statement" ? 1 : 0;
	}
	CHECK(misplaced == 2); // on a line in a node, and on a choice; not on the pool or its line
	CHECK(stray == 1);
}

// ---------------------------------------------------------------------------------------------------------------------------
// Which line

TEST_CASE("[Dialogue][Barks] the most specific matching line wins, and the trace says why the others did not") {
	Rig rig;
	rig.add(GREET);
	const Dictionary facts = rig.facts();
	// Two parts of a condition beat one, and one beats none.
	Dictionary r = rig.barks->trigger("greet", facts);
	CHECK(bool(r["played"]));
	CHECK(said_id(r) == "t-0002");
	CHECK(String(Dictionary(r["line"])["speaker"]) == "dockhand");
	CHECK(String(Dictionary(r["line"])["speaker_name"]) == "Dockhand");

	rig.weather->values["raining"] = true;
	rig.barks->tick(1.0);
	r = rig.barks->trigger("greet", facts);
	CHECK(said_id(r) == "t-0001");
	const String why = rig.barks->why_not("greet");
	CHECK(why.contains("Weather.raining == false")); // the part that failed, not the whole condition
	CHECK_FALSE(why.contains("Clock.hour < 12\n"));
	const Array cands = Dictionary(r)["candidates"];
	bool found_failed = false;
	for (int i = 0; i < cands.size(); i++) {
		const Dictionary c = cands[i];
		if (String(c["id"]) == "t-0002") {
			CHECK(String(c["verdict"]) == "condition");
			CHECK(PackedStringArray(c["failed"]) == PackedStringArray({ "Weather.raining == false" }));
			found_failed = true;
		}
	}
	CHECK(found_failed);

	// Only the unconditional lines are left at noon: Hello and the skipper's Oi, which tie.
	rig.clock_bag->values["hour"] = 14;
	HashSet<String> seen_ids;
	for (int i = 0; i < 8; i++) {
		rig.barks->tick(1.0);
		seen_ids.insert(said_id(rig.barks->trigger("greet", facts)));
	}
	CHECK(seen_ids.has("t-0003"));
	CHECK(seen_ids.has("t-0004"));
	CHECK_FALSE(seen_ids.has("t-0001"));
	CHECK(rig.heard->started.size() == 10);
}

TEST_CASE("[Dialogue][Barks] a higher priority line is picked before a more specific one, and a line is not said twice running") {
	Rig rig;
	rig.add(
			"speaker a \"A\"\n"
			"pool p {\n"
			"    a: Specific.  [if X.v == 1 and X.w == 2]  #id:p-0001\n"
			"    a: Important.  [priority 1]  #id:p-0002\n"
			"}\n"
			"pool q {\n"
			"    a: One.  #id:q-0001\n"
			"    a: Two.  #id:q-0002\n"
			"}\n");
	Ref<TestBag> x = bag(Dictionary({ { "v", 1 }, { "w", 2 } }));
	const Dictionary ctx = Dictionary({ { "X", x } });
	CHECK(said_id(rig.barks->trigger("p", ctx)) == "p-0002");
	String last;
	for (int i = 0; i < 6; i++) {
		const String id = said_id(rig.barks->trigger("q", ctx));
		CHECK(id != last);
		last = id;
	}
}

TEST_CASE("[Dialogue][Barks] a heavier line is picked more often among equals") {
	Rig rig;
	rig.add(
			"speaker a \"A\"\n"
			"pool p {\n"
			"    a: Rare.  #id:w-0001\n"
			"    a: Common.  [weight 9]  #id:w-0002\n"
			"}\n");
	// The two take turns by "said longest ago" first, so weight only breaks a tie: with one said, the other is older and is picked.
	// A tie is the very first pick, and many fresh runs of it:
	int common = 0;
	for (int i = 0; i < 200; i++) {
		rig.barks->reset();
		rig.barks->set_seed(1000 + i);
		common += said_id(rig.barks->trigger("p")) == "w-0002" ? 1 : 0;
	}
	CHECK(common > 150);
	CHECK(common < 200);
}

// ---------------------------------------------------------------------------------------------------------------------------
// Cooldowns

TEST_CASE("[Dialogue][Barks] a line's cooldown, a pool's, and an actor's own, each with the time left in the trace") {
	Rig rig;
	rig.add(
			"speaker g \"Guard\"\n"
			"pool by_line {\n"
			"    g: Now and then.  [cooldown 5s] [if true]  #id:c-0001\n"
			"    g: Filler.  #id:c-0002\n"
			"}\n"
			"pool by_pool  [cooldown 20s] {\n"
			"    g: Wave.  #id:c-0010\n"
			"}\n"
			"pool by_actor  [actor_cooldown 10s] {\n"
			"    g: Hi.  #id:c-0020\n"
			"}\n");
	CHECK(said_id(rig.barks->trigger("by_line")) == "c-0001");
	CHECK(said_id(rig.barks->trigger("by_line")) == "c-0002"); // the first one is cooling
	CHECK(rig.barks->why_not("by_line").contains("PLAYED"));
	rig.barks->tick(5.5);
	CHECK(said_id(rig.barks->trigger("by_line")) == "c-0001");
	Dictionary r = rig.barks->trigger("by_line");
	CHECK(said_id(r) == "c-0002");
	{
		const Array c = r["candidates"];
		bool cooling = false;
		for (int i = 0; i < c.size(); i++) {
			if (String(Dictionary(c[i])["id"]) == "c-0001") {
				cooling = String(Dictionary(c[i])["verdict"]) == "cooldown" && double(Dictionary(c[i])["wait"]) > 4.0;
			}
		}
		CHECK(cooling);
	}

	// The pool as a whole.
	CHECK(bool(rig.barks->trigger("by_pool")["played"]));
	r = rig.barks->trigger("by_pool");
	CHECK_FALSE(bool(r["played"]));
	CHECK(String(r["reason"]) == "pool_blocked");
	CHECK(rig.barks->why_not("by_pool").contains("cooling down"));
	CHECK(rig.heard->blocked.has("by_pool:pool_blocked"));
	rig.barks->tick(20.5);
	CHECK(bool(rig.barks->trigger("by_pool")["played"]));

	// One actor at a time: A says it, A may not again for a while, B may.
	DialogueActor *a = make_actor("A", "g");
	DialogueActor *b = make_actor("B", "g");
	CHECK(bool(rig.barks->bark(a, "by_actor")["played"]));
	rig.barks->tick(5.0); // the bark itself has ended; the cooldown has not
	CHECK_FALSE(a->is_barking());
	r = rig.barks->bark(a, "by_actor");
	CHECK_FALSE(bool(r["played"]));
	CHECK(rig.barks->why_not("by_actor").contains("used this pool a moment ago"));
	CHECK(bool(rig.barks->bark(b, "by_actor")["played"]));
	rig.barks->tick(6.0);
	CHECK(bool(rig.barks->bark(a, "by_actor")["played"]));
	drop_actor(a);
	drop_actor(b);
}

TEST_CASE("[Dialogue][Barks] once is remembered, and a cooldown survives a save") {
	Rig rig;
	rig.add(
			"speaker g \"Guard\"\n"
			"pool once_only {\n"
			"    g: First time only.  [once] [if true]  #id:o-0001\n"
			"    g: Filler.  #id:o-0002\n"
			"}\n"
			"pool often {\n"
			"    g: Often.  [cooldown 30s] [if true] [priority 1]  #id:o-0010\n"
			"    g: Filler.  #id:o-0011\n"
			"}\n");
	int firsts = 0;
	for (int i = 0; i < 5; i++) {
		firsts += said_id(rig.barks->trigger("once_only")) == "o-0001" ? 1 : 0;
	}
	CHECK(firsts == 1);

	CHECK(said_id(rig.barks->trigger("often")) == "o-0010"); // priority first
	CHECK(said_id(rig.barks->trigger("often")) == "o-0011"); // it is cooling
	const Dictionary saved = rig.barks->get_save_state();
	CHECK(saved.has("memory"));
	rig.barks->reset();
	CHECK(said_id(rig.barks->trigger("often")) == "o-0010"); // forgotten: it can be said at once
	rig.barks->reset();
	CHECK(rig.barks->set_save_state(saved) == OK);
	CHECK(said_id(rig.barks->trigger("often")) == "o-0011"); // remembered: still cooling after the load
	rig.barks->tick(31.0);
	CHECK(said_id(rig.barks->trigger("often")) == "o-0010");
}

// ---------------------------------------------------------------------------------------------------------------------------
// Actors: busy, interrupt, hold, quiet

TEST_CASE("[Dialogue][Barks] a bark shows for a while, a higher one interrupts it, a held one cannot be, and the actor stays quiet between") {
	Rig rig;
	rig.add(
			"speaker g \"Guard\"\n"
			"pool chatter {\n    g: Nice weather.  #id:i-0001\n}\n"
			"pool chatter2 {\n    g: Also.  #id:i-0002\n}\n"
			"pool nag [interrupt] {\n    g: Hey.  #id:i-0003\n}\n"
			"pool alarm [priority 5] {\n    g: Stop right there!  #id:i-0004\n}\n"
			"pool sneeze [hold] {\n    g: Achoo!  #id:i-0005\n}\n");
	DialogueActor *g = make_actor("Guard", "g");
	g->set_bark_cooldown(3.0);

	Dictionary r = rig.barks->bark(g, "chatter");
	CHECK(bool(r["played"]));
	CHECK(g->is_barking());
	CHECK(String(g->get_bubble_plain()) == "Nice weather.");
	CHECK(String(g->get_speaker_name()) == "Guard");

	// Same priority, no interrupt: busy. The trace says who is in the way.
	r = rig.barks->bark(g, "chatter2");
	CHECK_FALSE(bool(r["played"]));
	CHECK(String(r["reason"]) == "busy");
	CHECK(String(r["message"]).contains("Nice weather."));
	CHECK(g->get_bubble_plain() == "Nice weather.");

	// `interrupt` cuts off an equal one.
	r = rig.barks->bark(g, "nag");
	CHECK(bool(r["played"]));
	CHECK(rig.heard->finished.has("i-0001!"));
	CHECK(g->get_bubble_plain() == "Hey.");

	// A higher priority cuts off anything without `hold`.
	r = rig.barks->bark(g, "alarm");
	CHECK(bool(r["played"]));
	CHECK(rig.heard->finished.has("i-0003!"));
	CHECK(String(rig.barks->bark(g, "nag")["reason"]) == "busy"); // and a lower one cannot cut it off

	// It ends by itself after about a second and a bit more for the length of the line.
	CHECK(g->get_bark_duration(g->get_current_bark()) > 1200);
	g->set_bubble_time(2500); // bubble_time is milliseconds, like every fork time
	CHECK(g->get_bark_duration(g->get_current_bark()) == 2500);
	g->set_bubble_time(0);
	rig.barks->tick(3.0);
	CHECK_FALSE(g->is_barking());
	CHECK(rig.heard->finished.has("i-0004"));

	// Quiet for bark_cooldown seconds after: an equal or lower one waits, a higher one does not.
	r = rig.barks->bark(g, "chatter");
	CHECK_FALSE(bool(r["played"]));
	CHECK(String(r["reason"]) == "quiet");
	rig.barks->tick(3.5);
	CHECK(bool(rig.barks->bark(g, "chatter")["played"]));
	rig.barks->tick(5.0);
	CHECK(bool(rig.barks->bark(g, "alarm")["played"])); // quiet holds back an equal or lower bark; this one is higher

	// `hold`: nothing cuts it off, even a higher priority.
	rig.barks->tick(10.0);
	rig.barks->tick(10.0);
	CHECK(bool(rig.barks->bark(g, "sneeze")["played"]));
	r = rig.barks->bark(g, "alarm");
	CHECK_FALSE(bool(r["played"]));
	CHECK(String(r["reason"]) == "hold");
	CHECK(g->get_bubble_plain() == "Achoo!");
	g->stop_bark(); // the game may still stop it
	CHECK_FALSE(g->is_barking());
	drop_actor(g);
}

#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Dialogue][Barks] a trigger with no actor picks the speaker, the nearest actor says it, and the next best line takes over when one is busy") {
	Rig rig;
	rig.add(
			"speaker g \"Guard\"\n"
			"speaker c \"Cook\"\n"
			"pool call_out {\n"
			"    g: Guard line.  [priority 1]  #id:n-0001\n"
			"    c: Cook line.  #id:n-0002\n"
			"}\n");
	DialogueActor *near_g = make_actor("NearGuard", "g");
	DialogueActor *far_g = make_actor("FarGuard", "g");
	DialogueActor *cook = make_actor("Cook", "c");
	Node3D *p1 = memnew(Node3D);
	Node3D *p2 = memnew(Node3D);
	SceneTree::get_singleton()->get_root()->add_child(p1);
	SceneTree::get_singleton()->get_root()->add_child(p2);
	p1->set_position(Vector3(1, 0, 0));
	p2->set_position(Vector3(50, 0, 0));
	p1->add_child(near_g);
	p2->add_child(far_g);
	p1->add_child(cook);
	CHECK(rig.barks->get_actors("g").size() == 2);

	Dictionary r = rig.barks->trigger("call_out", Dictionary({ { "listener", Vector3(0, 0, 0) } }));
	CHECK(said_id(r) == "n-0001");
	CHECK(Object::cast_to<DialogueActor>(Variant(r["actor"]).get_validated_object()) == near_g);
	CHECK(near_g->is_barking());
	CHECK_FALSE(far_g->is_barking());
	// The nearest guard is busy with its priority 1 line, and it was the line said last: the cook has the next best one.
	r = rig.barks->trigger("call_out", Dictionary({ { "listener", Vector3(0, 0, 0) } }));
	CHECK(bool(r["played"]));
	CHECK(said_id(r) == "n-0002");
	CHECK(cook->is_barking());
	rig.barks->stop_all();
	CHECK_FALSE(near_g->is_barking());
	p1->remove_child(near_g);
	p1->remove_child(cook);
	p2->remove_child(far_g);
	drop_actor(near_g);
	drop_actor(far_g);
	drop_actor(cook);
	memdelete(p1);
	memdelete(p2);
}

TEST_CASE("[SceneTree][Dialogue][Barks] a listener makes an actor turn to face them while it talks, and the facts reach the conditions") {
	Rig rig;
	rig.add(
			"speaker g \"Guard\"\n"
			"pool near_far {\n"
			"    g: Come closer.  [if distance > 5]  #id:f-0001\n"
			"    g: Hello there, {actor.display_name}.  [if distance <= 5 and mood == \"calm\"]  #id:f-0002\n"
			"}\n");
	Node3D *body = memnew(Node3D);
	SceneTree::get_singleton()->get_root()->add_child(body);
	DialogueActor *g = memnew(DialogueActor);
	g->set_name("Guard");
	g->set_speaker_id("g");
	g->set_display_name("Gus");
	g->set_mood("calm");
	g->set_bubble_mode(DialogueActor::BUBBLE_NONE);
	g->set_face_listener(true);
	g->set_face_speed(0.0); // at once
	body->add_child(g);

	Dictionary r = rig.barks->bark(g, "near_far", Dictionary({ { "listener", Vector3(10, 0, 0) } }));
	CHECK(said_id(r) == "f-0001");
	rig.barks->tick(0.1);
	Vector3 forward = -body->get_global_transform().basis.get_column(2);
	CHECK(forward.x > 0.99); // a model looks down -Z: it now looks along +X
	rig.barks->tick(10.0);
	r = rig.barks->bark(g, "near_far", Dictionary({ { "listener", Vector3(0, 0, -3) } }));
	CHECK(said_id(r) == "f-0002");
	CHECK(String(Dictionary(r["line"])["plain"]) == "Hello there, Gus.");
	rig.barks->tick(0.1);
	forward = -body->get_global_transform().basis.get_column(2);
	CHECK(forward.z < -0.99);
	body->remove_child(g);
	memdelete(g);
	SceneTree::get_singleton()->get_root()->remove_child(body);
	memdelete(body);
}
#endif // _3D_DISABLED

TEST_CASE("[Dialogue][Barks] why not: a missing pool, a pool whose `when` fails, and a bark switched off say so") {
	Rig rig;
	Dictionary r = rig.barks->trigger("anything");
	CHECK(String(r["reason"]) == "no_pool");
	CHECK(rig.barks->why_not("anything").contains("add_resource"));
	rig.add(
			"speaker g \"Guard\"\n"
			"pool gated  when Level.alert > 2 {\n"
			"    g: Alert!  #id:w-0001\n"
			"}\n");
	Ref<TestBag> level = bag(Dictionary({ { "alert", 1 } }));
	r = rig.barks->trigger("gated", Dictionary({ { "Level", level } }));
	CHECK(String(r["reason"]) == "pool_blocked");
	CHECK(rig.barks->why_not("gated").contains("Level.alert > 2"));
	level->values["alert"] = 3;
	CHECK(bool(rig.barks->trigger("gated", Dictionary({ { "Level", level } }))["played"]));
	rig.barks->set_enabled(false);
	CHECK(String(rig.barks->trigger("gated")["reason"]) == "disabled");
	rig.barks->set_enabled(true);
	CHECK(rig.barks->why_not().contains("gated")); // the last one, with no name
	CHECK(rig.barks->why_not("never_asked").contains("No bark"));
	CHECK(rig.barks->get_history().size() >= 4);
}

TEST_CASE("[Dialogue][Barks] a pool still plays in a conversation, with the same rules") {
	Ref<DialogueResource> r = from_text(
			"speaker a \"A\"\n"
			"node start {\n"
			"    call chat\n"
			"    -> END\n"
			"}\n"
			"pool chat {\n"
			"    a: Low.  #id:x-0001\n"
			"    a: High.  [priority 3]  #id:x-0002\n"
			"}\n");
	DialogueRunner *run = memnew(DialogueRunner);
	CHECK(run->start(r) == OK);
	CHECK(run->get_plain() == "High.");
	memdelete(run);
}

#ifdef MODULE_HTML_UI_ENABLED
#ifndef _3D_DISABLED
TEST_CASE("[SceneTree][Dialogue][Barks] a bubble over a 3D actor is an HtmlView3D page that shows while it talks and goes when it is over") {
	Rig rig;
	rig.add("speaker g \"Guard\"\npool hi { g: Evening.  #id:h-0001 }\n");
	Node3D *body = memnew(Node3D);
	SceneTree::get_singleton()->get_root()->add_child(body);
	DialogueActor *g = memnew(DialogueActor);
	g->set_speaker_id("g");
	g->set_bubble_mode(DialogueActor::BUBBLE_HTML);
	body->add_child(g);
	CHECK(bool(rig.barks->bark(g, "hi")["played"]));
	Node3D *view = Object::cast_to<Node3D>(body->get_node_or_null(NodePath("DialogueBubble")));
	REQUIRE(view != nullptr);
	CHECK(String(view->get_class()) == "HtmlView3D");
	CHECK(view->is_visible());
	// The page's model is the actor: its text is what the bubble binds.
	Object *html_view = view->call("get_view");
	REQUIRE(html_view != nullptr);
	CHECK(html_view->get("model").get_validated_object() == g);
	CHECK(g->get_bubble_html() == "Evening.");
	// The bottom of the page sits at the offset, above the anchor.
	CHECK(view->get_global_position().y == doctest::Approx(2.3));
	rig.barks->tick(5.0);
	CHECK_FALSE(g->is_barking());
	CHECK_FALSE(view->is_visible());
	body->remove_child(g);
	memdelete(g);
	SceneTree::get_singleton()->get_root()->remove_child(body);
	memdelete(body);
}
#endif // _3D_DISABLED
#endif

} // namespace TestDialogueBarks
