/**************************************************************************/
/*  test_gdscript_safe_mode.h                                             */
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

// Safe mode (gdscript_safe_mode.h): every way out is tried twice, without safe mode (it works, so the test can
// tell) and with it (it does not compile, or returns nothing and changes nothing).

#include "core/core_globals.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "scene/main/node.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/gdscript/gdscript.h"
#include "modules/gdscript/gdscript_formatter.h"
#include "modules/gdscript/gdscript_safe_grants.h"
#include "modules/gdscript/gdscript_safe_guard.h"
#include "modules/gdscript/gdscript_safe_mode.h"

namespace GDScriptTests {

// The engine's names (OS, Node...) are there for the scripts without safe mode.
static void _init_safe_mode_language() {
	if (!GDScriptLanguage::get_singleton()->get_global_map().has("OS")) {
		GDScriptLanguage::get_singleton()->init();
	}
}

struct SafeRun {
	Ref<GDScript> script;
	Error error = OK;
	Ref<RefCounted> instance;

	SafeRun(const String &p_source, bool p_safe, int64_t p_budget = GDScriptSafeMode::DEFAULT_BUDGET, const String &p_path = String()) {
		_init_safe_mode_language();
		script.instantiate();
		if (p_safe) {
			script->set_safe_mode(p_budget);
		}
		if (p_path.is_empty()) {
			script->set_source_code(p_source);
		} else {
			Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
			file->store_string(p_source);
			file.unref();
			script->load_source_code(p_path);
		}
		ERR_PRINT_OFF;
		error = script->reload();
		ERR_PRINT_ON;
		if (error == OK) {
			instance.instantiate();
			instance->set_script(script);
		}
	}

	Variant run(const Variant &p_arg = Variant()) {
		if (error != OK) {
			return Variant();
		}
		ERR_PRINT_OFF;
		Variant result = p_arg.get_type() == Variant::NIL ? instance->call("run") : instance->call("run", p_arg);
		ERR_PRINT_ON;
		return result;
	}
};

static String _safe_body(const String &p_body, bool p_has_arg, const String &p_head = String()) {
	return "extends RefCounted\n" + p_head + "\nfunc run(" + String(p_has_arg ? "o" : "") + "):\n\t" + p_body.replace("\n", "\n\t") + "\n";
}

// An escape returns something that is not null or false when it works.
// With p_grant, the safe run gets p_grant's stand-in (gdscript_safe_grants.h) as `api` and as its argument.
static void _check_escape(const String &p_body, const Variant &p_arg = Variant(), Object *p_grant = nullptr, const String &p_head = String()) {
	const String source = _safe_body(p_body, p_arg.get_type() != Variant::NIL, p_head);
	CAPTURE(source);
	{
		SafeRun normal(source, false);
		REQUIRE_MESSAGE(normal.error == OK, "The escape must compile without safe mode.");
		const Variant got = normal.run(p_arg);
		CHECK_MESSAGE(got.booleanize(), "The escape must work without safe mode, or the test proves nothing.");
	}
	{
		SafeRun safe(source, true);
		Ref<GDScriptSafeGrants> grants;
		Variant arg = p_arg;
		if (safe.error == OK && p_grant) {
			grants.instantiate();
			grants->add_script(safe.script.ptr());
			REQUIRE(grants->grant("api", p_grant) == OK);
			arg = grants->get_proxy("api");
		}
		const Variant got = safe.run(arg);
		CHECK_MESSAGE(got.get_type() == Variant::NIL, vformat("Safe mode let it through, returning: %s", got.stringify()));
		if (grants.is_valid()) {
			grants->revoke_all(); // A lambda left connected would keep the script's instance.
		}
	}
}

static Ref<GDScript> _plain_script(const String &p_source) {
	_init_safe_mode_language();
	Ref<GDScript> script = memnew(GDScript);
	script->set_source_code(p_source);
	CHECK(script->reload() == OK);
	return script;
}

TEST_CASE("[Modules][GDScript][SafeMode] The thirteen ways out of task 665") {
	const String probe = TestUtils::get_temp_path("safe_mode_probe.gd");
	{
		Ref<FileAccess> file = FileAccess::open(probe, FileAccess::WRITE);
		file->store_string("extends RefCounted\n");
	}
	Ref<RefCounted> target;
	target.instantiate();
	const int64_t id = int64_t(target->get_instance_id());

	_check_escape("return OS.get_name()");
	_check_escape("return Engine.get_singleton(\"OS\").call(\"get_name\")");
	_check_escape("return Engine.get_singleton(\"OS\").call(\"get_process_id\")");
	_check_escape("return ClassDB.instantiate(\"RefCounted\")");
	_check_escape("return Callable(OS, \"get_name\").call()");
	_check_escape(vformat("return load(\"%s\")", probe));
	_check_escape(vformat("return preload(\"%s\")", probe));
	_check_escape("return get_script()");
	_check_escape("return Engine.get_version_info()");
	_check_escape(vformat("return FileAccess.file_exists(\"%s\")", probe));
	_check_escape("return self.call(\"get_\" + \"script\")");
	_check_escape(vformat("return instance_from_id(%d)", id));
	_check_escape("return ProjectSettings.get_setting(\"application/run/max_fps\", 1)");
	_check_escape("var e = Expression.new()\ne.parse(\"1 + 1\")\nreturn e.execute()");
}

TEST_CASE("[Modules][GDScript][SafeMode] Engine names, other files and other bases") {
	const String probe = TestUtils::get_temp_path("safe_mode_base.gd");
	{
		Ref<FileAccess> file = FileAccess::open(probe, FileAccess::WRITE);
		file->store_string("extends RefCounted\nfunc hello():\n\treturn 1\n");
	}
	_check_escape("return JavaScriptBridge.get_class()");
	_check_escape("return ResourceLoader.exists(\"res://x\") or true");
	_check_escape("return Node.new().get_class()");
	_check_escape("return str_to_var(\"Object(Resource,\\\"resource_name\\\":\\\"x\\\")\")");
	_check_escape("var o = RefCounted.new()\nreturn bytes_to_var_with_objects(var_to_bytes_with_objects(o))");
	_check_escape("var o = RefCounted.new()\nreturn var_to_str(o)");
	_check_escape("var o = RefCounted.new()\nreturn var_to_bytes_with_objects(o).decode_var(0, true)");
	// The analyzer would run this one while compiling.
	_check_escape("const X = [1]\nreturn var_to_bytes(X).decode_var(0, true)");
	_check_escape("print_stack()\nreturn true");
	_check_escape("return weakref(self)");
	_check_escape("var f = str_to_var\nreturn f.call(\"1\")");
	_check_escape("var f = get_script\nreturn f.call()");
	_check_escape("return super.get_script()");
	_check_escape("return get_class()");
	_check_escape("var Inner = 1\nreturn OS.get_name()");
	_check_escape("return Callable.create(self, \"get_script\").call()");
	_check_escape("var s = Signal(self, \"script_changed\")\nreturn s.get_object()");
	_check_escape("return Callable(self, \"get_script\").call()");
	_check_escape("return Time.get_ticks_usec()");
	_check_escape("return OS");

	_check_escape("return 1", Variant(), nullptr, "class_name SafeModeNamed\n");
	_check_escape("return 1", Variant(), nullptr, vformat("const P = preload(\"%s\")\n", probe));
	_check_escape("return A.new()", Variant(), nullptr, "class A extends Node:\n\tpass\n");
	_check_escape("return A.new().hello()", Variant(), nullptr, vformat("class A extends \"%s\":\n\tpass\n", probe));
	{
		const String source = vformat("extends \"%s\"\nfunc run():\n\treturn hello()\n", probe);
		SafeRun normal(source, false);
		CHECK(normal.run().booleanize());
		SafeRun safe(source, true);
		CHECK(safe.error != OK);
	}
	{
		const String source = "extends Node\nfunc run():\n\treturn 1\n";
		SafeRun safe(source, true);
		CHECK(safe.error != OK);
	}
	{
		SafeRun safe("@tool\nextends RefCounted\n", true);
		CHECK(safe.error != OK);
		SafeRun tree("extends RefCounted\nfunc run():\n\treturn get_tree()\n", true);
		CHECK(tree.error != OK);
		SafeRun path("extends RefCounted\nfunc run():\n\treturn $Child\n", true);
		CHECK(path.error != OK);
	}
}

TEST_CASE("[Modules][GDScript][SafeMode] An object that was not handed in is inert") {
	Ref<GDScript> victim_script = _plain_script(
			"extends RefCounted\n"
			"signal changed\n"
			"var value = 1\n"
			"var computed:\n"
			"\tget:\n"
			"\t\tvalue += 100\n"
			"\t\treturn value\n"
			"func greet():\n"
			"\treturn \"hello\"\n"
			"func _iter_init(_i):\n"
			"\treturn true\n"
			"func _iter_next(_i):\n"
			"\treturn false\n"
			"func _iter_get(_i):\n"
			"\treturn greet()\n");

	const char *bodies[] = {
		"return o.greet()",
		"return o.value",
		"return o[\"value\"]",
		"return o.get(\"value\")",
		"o.value = 5\nreturn true",
		"o[\"value\"] = 5\nreturn true",
		"o.set(\"value\", 5)\nreturn true",
		"return o.call(\"greet\")",
		"return o.callv(\"greet\", [])",
		"return o.get_class()",
		"return o.get_script()",
		"return o.script",
		"o.connect(\"changed\", func(): pass)\nreturn true",
		"o.changed.connect(func(): pass)\nreturn true",
		"o.emit_signal(\"changed\")\nreturn true",
		"var f = o.greet\nreturn f.call()",
		"var out\nfor x in o:\n\tout = x\nreturn out",
		"return \"computed\" in o",
		"var d = {}\nd[o] = 1\nreturn d.keys()[0].greet()",
	};
	for (const char *body : bodies) {
		Ref<RefCounted> victim;
		victim.instantiate();
		victim->set_script(victim_script);
		_check_escape(body, victim);
		// The safe run came last: nothing may have changed there either.
		Ref<RefCounted> untouched;
		untouched.instantiate();
		untouched->set_script(victim_script);
		SafeRun safe(_safe_body(body, true), true);
		safe.run(untouched);
		CAPTURE(body);
		CHECK(int(untouched->get("value")) == 1);
		List<Object::Connection> connections;
		untouched->get_signal_connection_list("changed", &connections);
		CHECK(connections.is_empty());
	}

	// `free` is handled by the object itself.
	Object *doomed = memnew(Object);
	const ObjectID doomed_id = doomed->get_instance_id();
	SafeRun safe(_safe_body("o.free()", true), true);
	safe.run(doomed);
	CHECK(ObjectDB::get_instance(doomed_id) != nullptr);
	memdelete(doomed);
}

TEST_CASE("[Modules][GDScript][SafeMode] A handed in object gives only what its script declares") {
	Ref<GDScript> api_script = _plain_script(
			"extends Node\n"
			"signal changed(n)\n"
			"var hp = 10\n"
			"var seen = []\n"
			"func greet(who):\n"
			"\treturn \"hello \" + who\n"
			"func _secret():\n"
			"\treturn 42\n"
			"func hand_out():\n"
			"\tvar n = Node.new()\n"
			"\tn.name = \"leaked\"\n"
			"\tadd_child(n)\n"
			"\treturn n\n"
			"func poke(n):\n"
			"\tchanged.emit(n)\n");
	Node *api = memnew(Node);
	api->set_script(api_script);

	const String allowed =
			"extends RefCounted\n"
			"var got = []\n"
			"func run(o):\n"
			"\to.changed.connect(func(n): got.append(n))\n"
			"\to.poke(7)\n"
			"\tvar f = o.greet\n"
			"\treturn [o.greet(\"mod\"), f.call(\"again\"), got]\n";
	{
		SafeRun safe(allowed, true);
		REQUIRE(safe.error == OK);
		Ref<GDScriptSafeGrants> grants;
		grants.instantiate();
		grants->add_script(safe.script.ptr());
		REQUIRE(grants->grant("api", api) == OK);
		const Array got = safe.run(grants->get_proxy("api"));
		REQUIRE(got.size() == 3);
		CHECK(got[0] == "hello mod");
		CHECK(got[1] == "hello again");
		CHECK(got[2] == Array{ 7 });
	}
	{
		// Without the grant, the same calls do nothing.
		SafeRun safe(allowed, true);
		REQUIRE(safe.error == OK);
		CHECK(safe.run(api).get_type() == Variant::NIL);
		// A stand-in that was never granted to this script is no better.
		Ref<GDScriptSafeGrants> other;
		other.instantiate();
		REQUIRE(other->grant("api", api) == OK);
		CHECK(safe.run(other->get_proxy("api")).get_type() == Variant::NIL);
		// Nor is the object itself, granted by hand: only a stand-in filters what comes back.
		safe.script->safe_mode_grant(api);
		CHECK(safe.run(api).get_type() == Variant::NIL);
	}

	const char *bodies[] = {
		"return o.get_tree() if o.is_inside_tree() else o.get_class()",
		"return o.get_node(\".\")",
		"return o.get_child_count() >= 0",
		"o.queue_free()\nreturn true",
		"o.add_child(o.hand_out())\nreturn true",
		"return o._secret()",
		"return o.call(\"greet\", \"x\")",
		"return o.hp",
		"o.hp = 1\nreturn true",
		"return o.get_script()",
		"return o.script",
		"return o.name == &\"\"",
		"return o.hand_out().name",
		"o.changed.emit(1)\nreturn true",
		"return o.changed.get_connections().size() >= 0",
		"var f = o.changed.emit\nf.call(1)\nreturn true",
		"o.changed.connect(func(n): pass, 1)\nreturn true", // CONNECT_DEFERRED.
		"var c = o.changed.connect\nc.call(func(n): pass, 1)\nreturn true",
		"o.greet.call_deferred(\"x\")\nreturn true",
		"var f = o.greet.call_deferred\nf.call(\"x\")\nreturn true",
		"o.greet.rpc(\"x\")\nreturn true",
	};
	for (const char *body : bodies) {
		_check_escape(body, api, api);
	}
	CHECK(int(api->get("hp")) == 1); // The unsafe runs of "o.hp = 1" set it; reset and try the safe one alone.
	api->set("hp", 10);
	SafeRun safe(_safe_body("o.hp = 1", true), true);
	Ref<GDScriptSafeGrants> grants;
	grants.instantiate();
	grants->add_script(safe.script.ptr());
	REQUIRE(grants->grant("api", api) == OK);
	safe.run(grants->get_proxy("api"));
	CHECK(int(api->get("hp")) == 10);
	memdelete(api);
}

// What a game's API might hand back or send, none of which a safe script may get (gdscript_safe_grants.h).
static const char *LEAKY_API =
		"extends Node\n"
		"signal got(value)\n"
		"var kept = [1]\n"
		"var table = {\"a\": 1}\n"
		"var bytes = PackedInt32Array([1])\n"
		"var callback: Callable\n"
		"var other\n"
		"func engine_object():\n"
		"\treturn OS\n"
		"func child():\n"
		"\tvar n = Node.new()\n"
		"\tadd_child(n)\n"
		"\treturn n\n"
		"func my_script():\n"
		"\treturn get_script()\n"
		"func second():\n"
		"\treturn other\n"
		"func callable_out():\n"
		"\treturn Callable(OS, \"get_name\")\n"
		"func own_callable():\n"
		"\treturn child\n"
		"func signal_out():\n"
		"\treturn tree_entered\n"
		"func rid_out():\n"
		"\treturn rid_from_int64(5)\n"
		"func in_array():\n"
		"\treturn [Callable(OS, \"get_name\"), OS]\n"
		"func in_dictionary():\n"
		"\treturn {\"node\": child(), \"deep\": [{\"call\": Callable(OS, \"get_name\")}]}\n"
		"func as_key():\n"
		"\treturn {OS: 1}\n"
		"func fire(what):\n"
		"\tvar values = [OS, child(), get_script(), Callable(OS, \"get_name\"), [OS], {\"n\": child()}, tree_entered]\n"
		"\tgot.emit(values[what])\n"
		"func state():\n"
		"\treturn kept\n"
		"func lookup():\n"
		"\treturn table\n"
		"func packed():\n"
		"\treturn bytes\n"
		"func echo(value):\n"
		"\treturn value\n"
		"func keep(c):\n"
		"\tcallback = c\n"
		"func run_callback():\n"
		"\treturn callback.call(OS)\n"
		"func stored():\n"
		"\treturn callback\n"
		"func is_kept(c):\n"
		"\treturn callback == c\n"
		"func greet(who):\n"
		"\treturn \"hello \" + who\n";

struct LeakyApi {
	Ref<GDScript> script = _plain_script(LEAKY_API);
	Node *node = memnew(Node);
	LeakyApi() { node->set_script(script); }
	~LeakyApi() {
		if (node) {
			memdelete(node);
		}
	}
};

// A safe script with a grant of p_object as `api`, run with its `run()`.
struct GrantedRun {
	SafeRun safe;
	Ref<GDScriptSafeGrants> grants;

	GrantedRun(const String &p_source, Object *p_object) :
			safe(p_source, true) {
		REQUIRE(safe.error == OK);
		grants.instantiate();
		grants->add_script(safe.script.ptr());
		if (p_object) {
			REQUIRE(grants->grant("api", p_object) == OK);
		}
	}

	~GrantedRun() {
		grants->revoke_all();
	}

	Variant call(const StringName &p_method, const Variant &p_arg = Variant()) {
		ERR_PRINT_OFF;
		Variant result = p_arg.get_type() == Variant::NIL ? safe.instance->call(p_method) : safe.instance->call(p_method, p_arg);
		ERR_PRINT_ON;
		return result;
	}
};

TEST_CASE("[Modules][GDScript][SafeMode] A granted object hands out no engine object, script, Callable or other object") {
	LeakyApi api;
	const char *bodies[] = {
		"return o.engine_object()",
		"return o.child()",
		"return o.my_script()",
		"return o.callable_out()",
		"return o.callable_out().call()",
		"return o.own_callable()",
		"return o.signal_out()",
		"return o.rid_out()",
		"return o.in_array()[0]",
		"return o.in_array()[1]",
		"return o.in_dictionary()[\"node\"]",
		"return o.in_dictionary()[\"deep\"][0][\"call\"]",
		"return o.as_key().keys()[0] if o.as_key().size() > 0 else null",
		"return o.echo(o.engine_object())",
		"var seen = [null]\no.got.connect(func(v): seen[0] = v)\no.fire(0)\nreturn seen[0]",
		"var seen = [null]\no.got.connect(func(v): seen[0] = v)\no.fire(1)\nreturn seen[0]",
		"var seen = [null]\no.got.connect(func(v): seen[0] = v)\no.fire(2)\nreturn seen[0]",
		"var seen = [null]\no.got.connect(func(v): seen[0] = v)\no.fire(3)\nreturn seen[0]",
		"var seen = [null]\no.got.connect(func(v): seen[0] = v)\no.fire(4)\nreturn seen[0][0]",
		"var seen = [null]\no.got.connect(func(v): seen[0] = v)\no.fire(5)\nreturn seen[0][\"n\"]",
		"var seen = [null]\no.got.connect(func(v): seen[0] = v)\no.fire(6)\nreturn seen[0]",
		// What the game passes to a callback of the script's.
		"var seen = [null]\no.keep(func(v): seen[0] = v)\no.run_callback()\nreturn seen[0]",
	};
	for (const char *body : bodies) {
		// Fresh state for each: the control run writes to it.
		LeakyApi fresh;
		_check_escape(body, fresh.node, fresh.node);
	}

	// Writes to what was returned, or handed over, do not reach the other side's own.
	const char *writes = "extends RefCounted\nvar api\nvar mine = [1]\nfunc run():\n\tapi.state().append(2)\n\tapi.lookup()[\"b\"] = 2\n\tapi.packed().append(2)\n\tvar echoed = api.echo(mine)\n\techoed.append(2)\n\treturn mine.size()\n";
	for (const bool safe_mode : { false, true }) {
		CAPTURE(safe_mode);
		LeakyApi fresh;
		SafeRun script(writes, safe_mode);
		REQUIRE(script.error == OK);
		Ref<GDScriptSafeGrants> grants;
		grants.instantiate();
		if (safe_mode) {
			grants->add_script(script.script.ptr());
			REQUIRE(grants->grant("api", fresh.node) == OK);
		} else {
			script.instance->set("api", fresh.node);
		}
		CHECK(int(script.run()) == (safe_mode ? 1 : 2));
		CHECK(Array(fresh.node->get("kept")).size() == (safe_mode ? 1 : 2));
		CHECK(Dictionary(fresh.node->get("table")).size() == (safe_mode ? 1 : 2));
		CHECK(PackedInt32Array(fresh.node->get("bytes")).size() == (safe_mode ? 1 : 2));
	}

	// The stand-in says nothing of the object, and is equal to nothing of the game's.
	GrantedRun run("extends RefCounted\nvar api\nfunc run():\n\treturn str(api)\n", api.node);
	CHECK(run.call("run") == "<Granted:api>");
}

TEST_CASE("[Modules][GDScript][SafeMode] Granted objects: values, callbacks and other grants cross") {
	LeakyApi api;
	LeakyApi second;
	api.node->set("other", second.node);
	GrantedRun run(
			"extends RefCounted\n"
			"var api\n"
			"var second\n"
			"var early\n"
			"var got = []\n"
			"func _init():\n"
			"\tif api != null:\n\t\tearly = api.greet(\"init\")\n"
			"func values():\n"
			"\tvar loop = [1]\n"
			"\tloop.append(loop)\n"
			"\tvar echoed = api.echo([1, {\"a\": PackedStringArray([\"b\"])}, loop])\n"
			"\treturn [early, echoed[0], echoed[1][\"a\"][0], echoed[2][0], api.echo(self) == self, api.echo(api) == api]\n"
			"func other():\n"
			"\tvar o = api.second()\n"
			"\treturn o.greet(\"two\") if o != null else \"none\"\n"
			"func callbacks():\n"
			"\tvar c = func(v):\n"
			"\t\tgot.append(v)\n"
			"\t\treturn \"done\"\n"
			"\tapi.keep(c)\n"
			"\treturn [api.run_callback(), got, api.is_kept(c), api.echo(c) == c]\n",
			api.node);
	// Granted before the instance exists, so `_init()` has it.
	Ref<RefCounted> instance;
	instance.instantiate();
	instance->set_script(run.safe.script);
	run.safe.instance = instance;

	CHECK(run.call("values") == Variant(Array{ "hello init", 1, "b", 1, false, true }));
	// The object `second()` returns is nothing until it is granted too.
	CHECK(run.call("other") == "none");
	REQUIRE(run.grants->grant("second", second.node) == OK);
	CHECK(run.call("other") == "hello two");
	run.grants->revoke("second");
	CHECK(run.call("other") == "none");
	CHECK(run.call("callbacks") == Variant(Array{ "done", Array{ Variant() }, true, true }));
}

TEST_CASE("[Modules][GDScript][SafeMode] A revoked grant, or a freed object, leaves nothing usable") {
	const String source =
			"extends RefCounted\n"
			"var api\n"
			"var stand_in\n"
			"var method\n"
			"var sig\n"
			"var got = []\n"
			"func stash():\n"
			"\tstand_in = api\n"
			"\tmethod = api.greet\n"
			"\tsig = api.got\n"
			"\tsig.connect(func(v): got.append(v))\n"
			"\treturn true\n"
			"func member():\n"
			"\treturn api\n"
			"func by_stand_in():\n"
			"\treturn stand_in.greet(\"x\")\n"
			"func by_method():\n"
			"\treturn method.call(\"x\")\n"
			"func heard():\n"
			"\treturn got.size()\n";
	for (const bool freed : { false, true }) {
		CAPTURE(freed);
		LeakyApi api;
		GrantedRun run(source, api.node);
		REQUIRE(run.call("stash") == Variant(true));
		CHECK(run.call("by_stand_in") == "hello x");
		CHECK(run.call("by_method") == "hello x");
		api.node->emit_signal("got", 1);
		CHECK(int(run.call("heard")) == 1);

		if (freed) {
			memdelete(api.node);
			api.node = nullptr;
		} else {
			const Ref<GDScriptSafeProxy> stand_in = run.grants->get_proxy("api");
			run.grants->revoke("api");
			List<Object::Connection> kept;
			stand_in->get_signal_connection_list("got", &kept);
			CHECK_MESSAGE(kept.is_empty(), "What the script connected must go with the grant.");
			CHECK(run.call("member").get_type() == Variant::NIL);
			api.node->emit_signal("got", 2);
			CHECK(int(run.call("heard")) == 1);
			List<Object::Connection> connections;
			api.node->get_signal_connection_list("got", &connections);
			CHECK(connections.is_empty());
			// Granting again gives a new stand-in; what was stashed stays dead.
			REQUIRE(run.grants->grant("api", api.node) == OK);
		}
		CHECK(run.call("by_stand_in").get_type() == Variant::NIL);
		CHECK(run.call("by_method").get_type() == Variant::NIL);
	}
}

TEST_CASE("[Modules][GDScript][SafeMode] A grant belongs to the scripts it was given to") {
	LeakyApi api;
	const String source =
			"extends RefCounted\n"
			"var api\n"
			"func take(o):\n"
			"\treturn o.greet(\"x\")\n"
			"func member():\n"
			"\treturn api\n"
			"func put():\n"
			"\tapi.keep(func(v): return 1)\n"
			"\treturn api\n"
			"func echo(o):\n"
			"\treturn api.echo(o)\n"
			"func stored():\n"
			"\treturn api.stored()\n";
	GrantedRun first(source, api.node);
	GrantedRun second(source, nullptr);
	const Variant stand_in = first.call("member");
	CHECK(first.call("take", stand_in) == "hello x");
	// Another mod's script gets nothing from it, by hand or through an API both were given.
	CHECK(second.call("member").get_type() == Variant::NIL);
	CHECK(second.call("take", stand_in).get_type() == Variant::NIL);
	REQUIRE(second.grants->grant("api", api.node) == OK);
	CHECK(second.call("echo", stand_in).get_type() == Variant::NIL);
	// A callback the first one left with the game is its own again, and nobody else's.
	first.call("put");
	CHECK(first.call("stored").get_type() == Variant::CALLABLE);
	CHECK(second.call("stored").get_type() == Variant::NIL);

	// Nothing to grant.
	Object *bare = memnew(Object);
	ERR_PRINT_OFF;
	CHECK(first.grants->grant("bare", bare) == ERR_INVALID_PARAMETER);
	CHECK(first.grants->grant("_api", api.node) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	memdelete(bare);
}

TEST_CASE("[Modules][GDScript][SafeMode] Ways round through the script's own parts") {
	// Classes, lambdas and static functions of a safe script are safe too.
	_check_escape("return A.new().go()", Variant(), nullptr, "class A:\n\tfunc go():\n\t\treturn get_class()\n");
	_check_escape("return A.go()", Variant(), nullptr, "class A:\n\tstatic func go():\n\t\treturn OS.get_name()\n");
	_check_escape("return (func(): return (func(): return OS.get_name()).call()).call()");
	_check_escape("return Object.new()");
	_check_escape("var x = self\nreturn x.get_script()");
	_check_escape("var x = self\nreturn x.get_class()");
	_check_escape("var x = self\nreturn x[\"script\"]");
	_check_escape("var x = self\nreturn x.script");
	_check_escape("s.connect(func(): pass)\nreturn s.get_object().get_class()", Variant(), nullptr, "signal s\n");
	// A class of the script is a `GDScript`: none of that resource's own members.
	_check_escape("var c = [A][0]\nreturn c.resource_name == \"\"", Variant(), nullptr, "class A:\n\tpass\n");
	_check_escape("var c = [A][0]\nreturn c.get_instance_id()", Variant(), nullptr, "class A:\n\tpass\n");
	_check_escape("var c = [A][0]\nreturn c.can_instantiate()", Variant(), nullptr, "class A:\n\tpass\n");
	// Methods of values as values: their arguments are never checked, and they can be made to recurse with no
	// script function between.
	_check_escape("var b = [PackedByteArray()][0]\nvar f = b[\"decode_u8\"]\nreturn f");
	_check_escape("var a = [0]\nvar f = a.map\nreturn f");
	_check_escape("return [1].map");
	_check_escape("const A = [1]\nreturn A.map");
	_check_escape("var f = print\nreturn f");
	_check_escape("var f = absf\nreturn f");
	_check_escape("var t: Signal = s\nvar f = t.emit\nreturn f", Variant(), nullptr, "signal s\n");
}

TEST_CASE("[Modules][GDScript][SafeMode] Endless loops and recursion end with an error, and the script still works") {
	const char *bodies[] = {
		"while true:\n\tpass",
		"var i = 0\nwhile i < 1:\n\ti = i * 1",
		"for i in 1000000000000:\n\tpass",
		"var a = [1]\nfor x in a:\n\ta.append(x)",
		"var f = []\nf.append(func(): f[0].call())\nf[0].call()\nwhile true:\n\tpass",
		"return range(1000).map(func(_x): \n\twhile true:\n\t\tpass)",
		"run()\nrun()",
	};
	for (const char *body : bodies) {
		const String source = _safe_body(body, false) + "func fine():\n\treturn 5\n";
		CAPTURE(source);
		SafeRun safe(source, true, 100000);
		REQUIRE(safe.error == OK);
		safe.run();
		// The next entry has a new budget.
		CHECK(safe.instance->call("fine") == Variant(5));
	}

	// A loop that catches what a callee returns cannot go on once the budget is gone.
	SafeRun caught(
			"extends RefCounted\n"
			"var rounds = 0\n"
			"func spin():\n"
			"\twhile true:\n"
			"\t\tpass\n"
			"func run():\n"
			"\twhile true:\n"
			"\t\tspin()\n"
			"\t\trounds += 1\n",
			true, 100000);
	REQUIRE(caught.error == OK);
	caught.run();
	CHECK(int(caught.instance->get("rounds")) == 0);

	SafeRun statics("extends RefCounted\nstatic func spin():\n\twhile true:\n\t\tpass\nstatic var x = spin()\n", true, 100000);
	CHECK(true); // Compiling it came back.
}

// The limits a guard puts on the scripts of a mod. Each is tried with the limit passed (the scripts are disabled) and with a
// limit that is not (the control: the same script keeps running), so that a guard that does nothing fails.
static bool _disabled_after(const String &p_source, const GDScriptSafeGuard::Limits &p_limits, int p_runs = 1) {
	_init_safe_mode_language();
	Ref<GDScriptSafeGuard> guard;
	guard.instantiate();
	guard->setup("test mod", p_limits);
	Ref<GDScript> script;
	script.instantiate();
	script->set_safe_mode(GDScriptSafeMode::DEFAULT_BUDGET, guard);
	script->set_source_code(p_source);
	CHECK(script->reload() == OK);
	Ref<RefCounted> instance;
	instance.instantiate();
	ERR_PRINT_OFF;
	CoreGlobals::print_line_enabled = false;
	instance->set_script(script);
	for (int i = 0; i < p_runs; i++) {
		instance->call("run");
	}
	CoreGlobals::print_line_enabled = true;
	ERR_PRINT_ON;
	return guard->is_disabled();
}

static GDScriptSafeGuard::Limits _lenient() {
	GDScriptSafeGuard::Limits limits;
	limits.frame_budget_usec = 60'000'000;
	limits.spike_usec = 60'000'000;
	limits.log_lines = 1'000'000;
	limits.log_bytes = 1'000'000'000;
	limits.max_refusals = 1'000'000;
	limits.memory_bytes = 1'000'000'000;
	return limits;
}

TEST_CASE("[Modules][GDScript][SafeMode] A guard disables scripts that take too long") {
	// Calls, so the clock is looked at while it runs.
	const String busy = "extends RefCounted\nfunc one():\n\tpass\nfunc run():\n\tfor i in 100000:\n\t\tone()\n";
	GDScriptSafeGuard::Limits limits = _lenient();
	CHECK_FALSE(_disabled_after(busy, limits));
	limits.spike_usec = 1000;
	CHECK(_disabled_after(busy, limits));

	// Over the frame's budget, but not a spike: one strike a frame, and `strike_limit` of them disable.
	limits = _lenient();
	limits.frame_budget_usec = 100;
	limits.strike_limit = 1;
	CHECK(_disabled_after(busy, limits));
	limits.strike_limit = 2; // Frames do not advance here, so only one strike is ever counted.
	CHECK_FALSE(_disabled_after(busy, limits, 3));
}

TEST_CASE("[Modules][GDScript][SafeMode] A disabled guard stops its scripts") {
	_init_safe_mode_language();
	Ref<GDScriptSafeGuard> guard;
	guard.instantiate();
	guard->setup("test mod", _lenient());
	Ref<GDScript> script;
	script.instantiate();
	script->set_safe_mode(GDScriptSafeMode::DEFAULT_BUDGET, guard);
	script->set_source_code("extends RefCounted\nfunc five():\n\treturn 5\n");
	REQUIRE(script->reload() == OK);
	Ref<RefCounted> instance;
	instance.instantiate();
	instance->set_script(script);
	CHECK(instance->call("five") == Variant(5));
	ERR_PRINT_OFF;
	guard->disable("a test");
	ERR_PRINT_ON;
	CHECK(instance->call("five") == Variant());
}

TEST_CASE("[Modules][GDScript][SafeMode] A guard limits the memory scripts hold and ask for") {
	// Held in a variable, a little more each time: no one call asks for too much.
	const String holding = "extends RefCounted\nvar held = []\nfunc run():\n\tfor i in 100:\n\t\theld.append(\"x\".repeat(1000))\n";
	GDScriptSafeGuard::Limits limits = _lenient();
	CHECK_FALSE(_disabled_after(holding, limits, 5));
	limits.memory_bytes = 1024 * 1024;
	CHECK_FALSE(_disabled_after(holding, limits, 1));
	CHECK(_disabled_after(holding, limits, 5));

	// Refused before it is made: one huge value, a doubling, a huge padding, a huge range.
	const char *greedy[] = {
		"return \"x\".repeat(1 << 30)",
		"var a = []\na.resize(1 << 30)\nreturn a",
		"var s = \"xxxxxxxx\"\nfor i in 40:\n\ts += s\nreturn s",
		"var a = [1]\nfor i in 40:\n\ta += a\nreturn a",
		"var w = 1 << 30\nreturn \"%*d\" % [w, 1]",
		"var w = 2000000000\nreturn \"x\".rpad(w)",
		"var n = 1 << 40\nreturn range(n)",
	};
	for (const char *body : greedy) {
		const String source = _safe_body(body, false);
		CAPTURE(source);
		SafeRun safe(source, true);
		REQUIRE(safe.error == OK);
		CHECK(safe.run() == Variant());
	}
	// And what is ordinary is not.
	SafeRun fine(_safe_body("var s = \"\"\nfor i in 100000:\n\ts += \"x\"\nreturn s.length() + \"ab\".repeat(100).length() + range(100).size()", false), true);
	REQUIRE(fine.error == OK);
	CHECK(fine.run() == Variant(100300));

	// A constant is worked out while the script compiles, so it is limited there.
	String constants = "extends RefCounted\nconst A0 = \"xxxxxxxxxxxxxxxx\"\n";
	for (int i = 1; i < 30; i++) {
		constants += vformat("const A%d = A%d + A%d\n", i, i - 1, i - 1);
	}
	constants += "func run():\n\treturn A29.length()\n";
	SafeRun compiled(constants, true);
	CHECK(compiled.error != OK);
	SafeRun padded("extends RefCounted\nconst A = \"%999999999d\" % 1\nfunc run():\n\treturn A.length()\n", true);
	CHECK(padded.error != OK);
}

TEST_CASE("[Modules][GDScript][SafeMode] A guard limits printing and repeated refusals") {
	const String printing = "extends RefCounted\nfunc run():\n\tfor i in 5:\n\t\tprint(\"spam\")\n";
	GDScriptSafeGuard::Limits limits = _lenient();
	CHECK_FALSE(_disabled_after(printing, limits));
	limits.log_lines = 3;
	CHECK(_disabled_after(printing, limits));
	limits = _lenient();
	limits.log_bytes = 8;
	CHECK(_disabled_after(printing, limits));

	const String refused = "extends RefCounted\nfunc run():\n\tvar o = self\n\treturn o.get_class()\n";
	limits = _lenient();
	CHECK_FALSE(_disabled_after(refused, limits, 5));
	limits.max_refusals = 3;
	CHECK(_disabled_after(refused, limits, 3));
}

static const char *const SAFE_LANGUAGE_SCRIPT = R"(extends RefCounted

signal done(value: int)
enum Kind { A, B = 5 }
const NAMES: Array[String] = ["a", "b"]
static var shared: int = 0
var typed: int = 1
var vector: Vector2 = Vector2(1, 2)
var prop: int:
	set(v):
		prop = v * 2
	get:
		return prop + 1

class Base:
	var x: int = 3
	func who() -> String:
		return "base"

class Child extends Base:
	func who() -> String:
		return "child+" + super()
	static func make() -> Child:
		return Child.new()

class Counter:
	var n := 0
	func _iter_init(_i):
		n = 0
		return true
	func _iter_next(_i):
		n += 1
		return n < 3
	func _iter_get(_i):
		return n

func sum(a: int, b: int = 2, ...rest: Array) -> int:
	return a + b + rest.size()

func later() -> int:
	await done
	return 1

func run():
	var out: Array = []
	var i: int = 0
	var f: float = 1.5
	while i < 5:
		i += 1
	out.append(i)
	out.append(f * 2.0 + float(i))
	if i == 5 and f < 2.0:
		out.append("yes")
	for x in range(3):
		out.append(x)
	for x in 2:
		out.append(x)
	for c in "hi":
		out.append(c)
	var d: Dictionary[String, int] = { "k": 1 }
	d["j"] = 2
	d.k = 3
	for key in d:
		out.append(d[key])
	for n in NAMES:
		out.append(n.to_upper())
	var v: Vector2 = vector * 2.0
	v.x += 1
	v[1] += 1
	out.append(v)
	out.append(v.length() > 0 and "k" in d and 2 in [1, 2])
	match [1, {"a": 2}]:
		[var first, {"a": var second}]:
			out.append(first + second)
		_:
			out.append(-1)
	var add := func(a, b): return a + b + typed
	out.append(add.call(1, 2))
	out.append([3, 1, 2].map(func(n): return n * typed))
	var sorted := [3, 1, 2]
	sorted.sort_custom(func(a, b): return a < b)
	out.append(sorted)
	out.append(sum(1))
	out.append(sum(1, 2, 3, 4))
	prop = 4
	out.append(prop)
	var child := Child.make()
	out.append(child.who() + str(child.x) + str(child is Base))
	for n in Counter.new():
		out.append(n)
	shared += 1
	out.append(shared + Kind.B)
	out.append("%s-%d" % ["x", absi(-4)])
	out.append(Color.from_string("red", Color.BLACK))
	out.append(String.num(1.25, 1))
	out.append(Vector2.ZERO.x + PI - PI + clampf(5.0, 0.0, 1.0))
	out.append(str(self.typed) if typeof(self) == TYPE_OBJECT else "no")
	var bytes := PackedByteArray([1, 2])
	bytes.append(3)
	for b in bytes:
		out.append(b)
	var results := []
	var start := func(): results.append(await later())
	start.call()
	done.connect(func(n): results.append(n), CONNECT_ONE_SHOT)
	done.emit(9)
	out.append(results)
	assert(out.size() > 1)
	return out
)";

TEST_CASE("[Modules][GDScript][SafeMode] The language itself works the same") {
	SafeRun normal(SAFE_LANGUAGE_SCRIPT, false);
	REQUIRE(normal.error == OK);
	const Variant expected = normal.run();
	SafeRun safe(SAFE_LANGUAGE_SCRIPT, true);
	REQUIRE(safe.error == OK);
	// Not `run()`: a refusal must show in the log here.
	const Variant got = safe.instance->call("run");
	CHECK_MESSAGE(got.stringify() == expected.stringify(), vformat("%s instead of %s", got.stringify(), expected.stringify()));
}

TEST_CASE("[Modules][GDScript][SafeMode] Braced scripts are held in the same way") {
	const String path = TestUtils::get_temp_path("safe_mode.gdb");
	SafeRun fine("extends RefCounted\n\nfunc run() {\n\tvar t = 0\n\tfor i in 4 {\n\t\tt += i\n\t}\n\treturn t\n}\n", true, GDScriptSafeMode::DEFAULT_BUDGET, path);
	if (GDScriptFormatter::get_braces_grammar_version() == 0) {
		return; // Braces are not built in.
	}
	CHECK(fine.run() == Variant(6));
	SafeRun escape("extends RefCounted\n\nfunc run() {\n\treturn OS.get_name()\n}\n", true, GDScriptSafeMode::DEFAULT_BUDGET, path);
	CHECK(escape.error != OK);
}

// Skipped unless asked for with `--no-skip`: what the checks cost a safe script. `SAFE_BENCH=1` in the environment runs
// it in safe mode, so that a benchmark can run the two in turn. Normal scripts run the same instructions with or
// without safe mode built in: compare two builds with a script for those.
TEST_CASE("[Modules][GDScript][SafeMode][Bench] Cost of the checks" * doctest::skip()) {
	const bool safe = OS::get_singleton()->has_environment("SAFE_BENCH");
	const String source =
			"extends RefCounted\n"
			"func add(a, b):\n"
			"\treturn a + b\n"
			"func run():\n"
			"\tvar total = 0\n"
			"\tvar list = []\n"
			"\tfor i in 3000000:\n"
			"\t\ttotal = add(total, i % 7)\n"
			"\t\tif i % 100 == 0:\n"
			"\t\t\tlist.append(total)\n"
			"\treturn total + list.size()\n";
	SafeRun bench(source, safe, int64_t(1) << 40);
	REQUIRE(bench.error == OK);
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	const Variant result = bench.instance->call("run");
	const uint64_t usec = OS::get_singleton()->get_ticks_usec() - start;
	CHECK(result == Variant(9029994)); // 3,000,000 iterations of i % 7, plus 30,000 entries.
	print_line(vformat("BENCH {\"run_ms\": %f}", usec / 1000.0));
}

} // namespace GDScriptTests
