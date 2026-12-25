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
static void _check_escape(const String &p_body, const Variant &p_arg = Variant(), const Object *p_grant = nullptr, const String &p_head = String()) {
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
		if (safe.error == OK && p_grant) {
			safe.script->safe_mode_grant(p_grant);
		}
		const Variant got = safe.run(p_arg);
		CHECK_MESSAGE(got.get_type() == Variant::NIL, vformat("Safe mode let it through, returning: %s", got.stringify()));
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
		safe.script->safe_mode_grant(api);
		const Array got = safe.run(api);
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
		// Task 805p: the same through a value whose type the compiler knows.
		"var s: Signal = o.changed\ns.emit(1)\nreturn true",
		"var s: Signal = o.changed\ns.connect(func(n): pass, 1)\nreturn true",
		"var s: Signal = o.changed\nreturn s.get_connections().size() >= 0",
		"var f: Callable = o.greet\nf.call_deferred(\"x\")\nreturn true",
		"var f: Callable = o.greet\nvar g = f.call_deferred\ng.call(\"x\")\nreturn true",
		"var t: Object = o\nreturn t.get_child_count() >= 0",
		"var t: Object = o\nreturn t._secret()",
	};
	for (const char *body : bodies) {
		_check_escape(body, api, api);
	}
	CHECK(int(api->get("hp")) == 1); // The unsafe runs of "o.hp = 1" set it; reset and try the safe one alone.
	api->set("hp", 10);
	SafeRun safe(_safe_body("o.hp = 1", true), true);
	safe.script->safe_mode_grant(api);
	safe.run(api);
	CHECK(int(api->get("hp")) == 10);
	memdelete(api);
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
		// Task 805p: where loop turns and calls are what is counted, these are the ways to spend time without a turn.
		"while true:\n\tcontinue",
		"for i in 1000000000000:\n\tcontinue",
		"var i: int = 0\nwhile i >= 0:\n\ti += 1",
		"for i: int in 1000000000000:\n\tif i > 5:\n\t\tcontinue",
		"fib(60)",
		"fib_typed(60)",
		"var f = [null]\nf[0] = func(n): return 1 if n < 2 else f[0].call(n - 1) + f[0].call(n - 2)\nf[0].call(60)",
		"for x in forever():\n\tpass",
		"return range(1000).map(func(_x): \n\twhile true:\n\t\tpass)",
		"run()\nrun()",
	};
	for (const char *body : bodies) {
		const String source = _safe_body(body, false) + "func fine():\n\treturn 5\n"
														"func fib(n):\n\treturn 1 if n < 2 else fib(n - 1) + fib(n - 2)\n"
														"func fib_typed(n: int) -> int:\n\tif n < 2:\n\t\treturn 1\n\treturn fib_typed(n - 1) + fib_typed(n - 2)\n"
														"class Forever:\n\tfunc _iter_init(_i):\n\t\treturn true\n\tfunc _iter_next(_i):\n\t\treturn true\n\tfunc _iter_get(_i):\n\t\treturn 1\n"
														"func forever():\n\treturn Forever.new()\n";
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
	// Where every instruction is counted the caller stops at once. Where loop turns and calls are counted it stops
	// at the end of that turn: it can finish the line it was on, and cannot start another turn or call.
	CHECK(int(caught.instance->get("rounds")) <= (GDScriptSafeMode::get_level() >= GDScriptSafeMode::LEVEL_BACK_EDGE ? 1 : 0));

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

// Task 805p. A guard remembers the last object it let through (a class of the file, or one object). What it remembers
// must never answer for another object.
TEST_CASE("[Modules][GDScript][SafeMode] A remembered answer is not carried to another object") {
	Ref<GDScript> api_script = _plain_script(
			"extends RefCounted\n"
			"var value = 1\n"
			"func greet():\n"
			"\treturn \"hello\"\n"
			"func size():\n"
			"\treturn 99\n");
	Ref<RefCounted> handed_in;
	handed_in.instantiate();
	handed_in->set_script(api_script);
	Ref<RefCounted> other;
	other.instantiate();
	other->set_script(api_script);

	const char *head =
			"var got = []\n"
			"class Mine:\n"
			"\tvar value = 7\n"
			"\tfunc greet():\n"
			"\t\treturn \"mine\"\n"
			"\tfunc size():\n"
			"\t\treturn 1\n"
			"func mine():\n"
			"\treturn Mine.new()\n";
	const char *bodies[] = {
		"got.append(o.greet())",
		"got.append(o.value)",
		"o.value = 5\ngot.append(1)",
		"got.append(o.size())",
		"got.append(o.call(\"greet\"))",
		"var t: Object = o\ngot.append(t.greet())",
		"var t: RefCounted = o\ngot.append(t.value)",
	};
	for (const char *body : bodies) {
		// What the body asks for: a function the object's script declares, a property, or a function of the engine.
		const bool property = String(body).contains("value");
		const bool native = String(body).contains("call(");
		for (int order = 0; order < 4; order++) {
			// `a` was handed in, `b` has the same script and was not, `mine()` is an instance of the script's own
			// class. How many entries answer before the first that may not: a handed in object gives its functions
			// and no property, the script's own object gives both, and nobody gives the engine's functions.
			static const char *lists[4] = { "[a, b]", "[b, a]", "[mine(), b]", "[mine(), a, mine(), b, a]" };
			static const int entries[4] = { 2, 2, 2, 5 };
			static const int answers_function[4] = { 1, 0, 1, 3 };
			static const int answers_property[4] = { 0, 0, 1, 1 };
			const int expected = native ? 0 : (property ? answers_property[order] : answers_function[order]);

			const String source = String("extends RefCounted\n") + head + "func run(a, b):\n\tfor o in " + lists[order] + ":\n\t\t" + String(body).replace("\n", "\n\t\t") + "\n\treturn got.size()\n";
			CAPTURE(source);
			// Without safe mode every entry answers, so the count below means something.
			{
				SafeRun normal(source, false);
				REQUIRE(normal.error == OK);
				ERR_PRINT_OFF;
				normal.instance->call("run", handed_in, other);
				ERR_PRINT_ON;
				CHECK(Array(normal.instance->get("got")).size() == entries[order]);
			}
			other->set("value", 1);
			handed_in->set("value", 1);
			SafeRun safe(source, true);
			REQUIRE(safe.error == OK);
			safe.script->safe_mode_grant(handed_in.ptr());
			// Twice: the second time the code has seen every entry before.
			for (int pass = 0; pass < 2; pass++) {
				ERR_PRINT_OFF;
				const Variant returned = safe.instance->call("run", handed_in, other);
				ERR_PRINT_ON;
				CHECK(returned.get_type() == Variant::NIL);
				CHECK(Array(safe.instance->get("got")).size() == expected * (pass + 1));
				CHECK(int(other->get("value")) == 1);
				CHECK(int(handed_in->get("value")) == 1);
			}
		}
	}

	// Objects the game handed in take turns at one place in the code: the script they share is remembered, and whether
	// each one was handed in is asked every time.
	{
		Ref<RefCounted> third;
		third.instantiate();
		third->set_script(api_script);
		SafeRun safe("extends RefCounted\nvar got = []\nfunc run(list):\n\tfor o in list:\n\t\tgot.append(o.greet())\n\treturn got.size()\n", true);
		REQUIRE(safe.error == OK);
		safe.script->safe_mode_grant(handed_in.ptr());
		safe.script->safe_mode_grant(third.ptr());
		const Array list = { handed_in, third, handed_in, third, other, handed_in };
		CHECK(safe.run(list).get_type() == Variant::NIL);
		CHECK(Array(safe.instance->get("got")).size() == 4);
		const Array allowed = { third, handed_in, third };
		CHECK(safe.run(allowed) == Variant(7));
	}
	// The same script on objects of two engine classes: what the engine gives the second, its script does not.
	{
		Ref<GDScript> wide_script = _plain_script("extends Object\nfunc get_reference_count():\n\treturn 5\n");
		Object *plain = memnew(Object);
		plain->set_script(wide_script);
		Ref<RefCounted> counted;
		counted.instantiate();
		counted->set_script(wide_script);
		SafeRun safe("extends RefCounted\nvar got = []\nfunc run(list):\n\tfor o in list:\n\t\tgot.append(o.get_reference_count())\n\treturn got.size()\n", true);
		REQUIRE(safe.error == OK);
		safe.script->safe_mode_grant(plain);
		safe.script->safe_mode_grant(counted.ptr());
		const Array list = { plain, plain, counted };
		CHECK(safe.run(list).get_type() == Variant::NIL);
		CHECK(Array(safe.instance->get("got")) == Array{ 5, 5 });
		memdelete(plain);
	}

	// A plain value first (the guard lets a value through without asking), then an object with a function of that name.
	{
		SafeRun safe("extends RefCounted\nvar got = []\nfunc run(b):\n\tfor o in [[1, 2], {}, b]:\n\t\tgot.append(o.size())\n\treturn got\n", true);
		REQUIRE(safe.error == OK);
		ERR_PRINT_OFF;
		CHECK(safe.instance->call("run", other).get_type() == Variant::NIL);
		ERR_PRINT_ON;
		CHECK(Array(safe.instance->get("got")) == Array{ 2, 0 });
	}
	// A Callable first (`call` is fine on one), then an object that has a `call` of its own, as every object does.
	{
		SafeRun safe("extends RefCounted\nvar got = []\nfunc run(b):\n\tfor o in [func(x): return x, b]:\n\t\tgot.append(o.call(\"greet\"))\n\treturn got\n", true);
		REQUIRE(safe.error == OK);
		CHECK(safe.run(other).get_type() == Variant::NIL);
		CHECK(Array(safe.instance->get("got")) == Array{ "greet" });
	}

	// An object that was handed in, let through, and then freed by the game: the script still holds it.
	{
		Ref<GDScript> node_script = _plain_script("extends Node\nfunc greet():\n\treturn \"hello\"\n");
		Node *node = memnew(Node);
		node->set_script(node_script);
		SafeRun safe("extends RefCounted\nvar kept\nfunc run(o):\n\tkept = o\n\treturn again()\nfunc again():\n\treturn kept.greet()\n", true);
		REQUIRE(safe.error == OK);
		safe.script->safe_mode_grant(node);
		CHECK(safe.run(node) == Variant("hello"));
		CHECK(safe.instance->call("again") == Variant("hello"));
		memdelete(node);
		ERR_PRINT_OFF;
		CHECK(safe.instance->call("again").get_type() == Variant::NIL);
		ERR_PRINT_ON;
	}
}

// Task 805p. With a static type the compiler writes instructions that are never checked when they run. These are the
// ways out again through a value whose type it knows.
TEST_CASE("[Modules][GDScript][SafeMode] A static type opens nothing") {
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
		"var t: Object = o\nreturn t.get_class()",
		"var t: Object = o\nreturn t.get_script()",
		"var t: Object = o\nreturn t.call(\"greet\")",
		"var t: RefCounted = o\nreturn t.get_reference_count()",
		"var t: RefCounted = o\nreturn t.get_instance_id()",
		"var t: Object = o\nreturn \"computed\" in t",
		"var t: Object = o\nreturn t[\"value\"]",
		"var t: Object = o\nt[\"value\"] = 5\nreturn true",
		"var t: Object = o\nreturn t.get(\"value\")",
		"var t: Object = o\nvar out\nfor x in t:\n\tout = x\nreturn out",
		"var a: Array = [o]\nreturn a[0].greet()",
		"var a: Array[Object] = [o]\nreturn a[0].greet()",
		"var a: Array[RefCounted] = [o]\nfor x in a:\n\treturn x.greet()",
		"var d: Dictionary = { \"k\": o }\nreturn d.k.greet()",
		"var d: Dictionary = { \"k\": o }\nreturn d[\"k\"].value",
		"var d: Dictionary[String, Object] = { \"k\": o }\nreturn d[\"k\"].greet()",
		"var a: Array = [1]\nvar f = a.map\nreturn f",
		"var a: Array[int] = [1]\nreturn a.map",
		"var s: String = \"x\"\nvar f = s.length\nreturn f",
		"var v: Vector2 = Vector2.ONE\nvar f = v.length\nreturn f",
		"var b: PackedByteArray = PackedByteArray([1])\nvar ks = [\"decode_u8\"]\nvar f = b[ks[0]]\nreturn f",
		"var b := PackedByteArray([1])\nvar ks = [&\"decode_u8\"]\nreturn b[ks[0]]",
		"var ks = [&\"map\"]\nvar a: Array = [1]\nreturn a[ks[0]]",
		"var ks: Array = [&\"map\"]\nvar a: Array[int] = [1]\nvar k: Variant = ks[0]\nreturn a[k]",
		"var f: Callable = o.greet\nreturn f.call()",
		"var s: Signal = o.changed\ns.emit()\nreturn true",
		"var s: Signal = o.changed\ns.connect(func(): pass)\nreturn true",
		"var s: Signal = o.changed\nreturn s.get_connections().size() >= 0",
		"var f: Callable = func(): return 1\nf.call_deferred()\nreturn true",
		"var f: Callable = func(): return 1\nvar g = f.call_deferred\nreturn g",
		"var f: Callable = func(): return 1\nreturn f.bind(1).get_bound_arguments_count() and f.callv",
	};
	for (const char *body : bodies) {
		Ref<RefCounted> victim;
		victim.instantiate();
		victim->set_script(victim_script);
		_check_escape(body, victim);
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

	// A typed slot never holds a value of another type: the function stops where one would get in. The instructions that
	// trust a static type rest on this, and so must a build without the debug checks (not tried here).
	const char *wrong[] = {
		"var v = [1]\nvar n: int = v\nreturn n + 1",
		"var v = \"a\"\nvar a: Array = v\nreturn a.size()",
		"var c: Inner = null\nvar s: String = c.label()\nreturn s.length()",
		"var v = 5\nvar c: Inner = v\nreturn c.label()",
		"var v = [\"a\"]\nvar a: Array[int] = v\nreturn a[0] + 1",
		"var a: Array[int] = [1]\nvar v = a\nv.append(\"a\")\nreturn a[1] + 1",
		"var v = [\"a\"]\nvar t: int = 0\nfor n: int in v:\n\tt += n\nreturn t",
		"var v = \"a\"\nreturn takes_int(v)",
		"var z: int = 0\nvar n: int = 5 / z\nreturn n + 1",
		"var z: int = 0\nvar n: int = 5 % z\nreturn n + 1",
	};
	for (const char *body : wrong) {
		SafeRun safe(_safe_body(body, false, "class Inner:\n\tfunc label() -> String:\n\t\treturn \"a\"\nfunc takes_int(n: int) -> int:\n\treturn n + 1\n"), true);
		CAPTURE(body);
		REQUIRE(safe.error == OK);
		CHECK(safe.run().get_type() == Variant::NIL);
	}

	// The static type of a class of the script's own file is trusted for what that class declares. So such a slot must
	// never hold another object, and what the class does not declare is still looked at when it runs.
	const char *own_head =
			"signal mine\n"
			"var hits = 0\n"
			"class Inner:\n"
			"\tvar hp = 1\n"
			"\tfunc label() -> String:\n"
			"\t\treturn \"a\"\n"
			"\tfunc greet():\n"
			"\t\treturn \"inner\"\n"
			"func takes_inner(e: Inner):\n"
			"\treturn e.greet()\n"
			"func gives_inner() -> Inner:\n"
			"\tvar a = [null]\n"
			"\ta[0] = kept\n"
			"\treturn a[0]\n"
			"var kept\n";
	const char *own_typed[] = {
		"var a = [o]\nvar e: Inner = a[0]\nreturn e.greet()",
		"var a = [o]\nvar e := a[0] as Inner\nreturn e.greet()",
		"return takes_inner(o)",
		"kept = o\nreturn gives_inner().greet()",
		"var a: Array[Inner] = []\nvar u = a\nu.append(o)\nreturn a[0].greet()",
		"var u = [o]\nvar a: Array[Inner] = u\nreturn a[0].greet()",
		"var u = [o]\nfor e: Inner in u:\n\treturn e.greet()",
		"var e: Inner = null\nreturn e.greet()",
		"var e: Inner = Inner.new()\nreturn e.get_reference_count()",
		"var e: Inner = Inner.new()\nreturn e.call(\"greet\")",
		"var e: Inner = Inner.new()\nreturn e.get(\"hp\")",
		"var e: Inner = Inner.new()\ne.set_script(null)\nreturn true",
		"var e: Inner = Inner.new()\nreturn e.script",
		"var e: Inner = Inner.new()\ne.script = null\nreturn true",
		// A signal of an object the game handed in, held in a variable: only the script's own names are vouched for.
		"var mine_too: Signal = o.changed\nmine_too.emit()\nreturn true",
		"var mine_too = o.changed\nmine_too.emit()\nreturn true",
		"var mine_too = o.changed\nmine_too.connect(func(): pass, CONNECT_DEFERRED)\nreturn true",
		// A deferred connection, on the script's own signal too.
		"mine.connect(func(): hits += 1, CONNECT_DEFERRED)\nreturn true",
		"mine.connect(func(): hits += 1, 1)\nreturn true",
	};
	for (const char *body : own_typed) {
		Ref<RefCounted> victim;
		victim.instantiate();
		victim->set_script(victim_script);
		SafeRun safe(_safe_body(body, true, own_head), true);
		CAPTURE(String(body));
		REQUIRE(safe.error == OK);
		// Handed in, so that its signal can be read at all: what is refused is what comes after.
		safe.script->safe_mode_grant(victim.ptr());
		CHECK(safe.run(victim).get_type() == Variant::NIL);
		CHECK(int(victim->get("value")) == 1);
		List<Object::Connection> connections;
		victim->get_signal_connection_list("changed", &connections);
		CHECK(connections.is_empty());
		safe.instance->get_signal_connection_list("mine", &connections);
		CHECK(connections.is_empty());
	}
	// And what the class declares works, with no look when it runs.
	{
		SafeRun safe(_safe_body("var e: Inner = Inner.new()\ne.hp += 4\nmine.connect(func(): hits += e.hp)\nmine.emit()\nvar f = e.greet\nreturn [e.greet(), e.label(), e.hp, hits, takes_inner(e), f.call(), mine.get_connections().size()]", true, own_head), true);
		REQUIRE(safe.error == OK);
		CHECK(safe.run(1).stringify() == "[\"inner\", \"a\", 5, 5, \"inner\", \"inner\", 1]");
	}
}

// Task 805p. The count is not time: a host gives a mod a slice of each frame instead.
TEST_CASE("[Modules][GDScript][SafeMode] A time slice ends every entry, and the next slice starts afresh") {
	SafeRun safe(
			"extends RefCounted\n"
			"var turns = 0\n"
			"func run():\n"
			"\twhile true:\n"
			"\t\tturns += 1\n"
			"func short():\n"
			"\tvar t = 0\n"
			"\tfor i in 10:\n"
			"\t\tt += i\n"
			"\treturn t\n",
			true, 1000);
	REQUIRE(safe.error == OK);

	// Far more steps than the count budget of the script, which a slice replaces.
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	GDScriptSafeMode::begin_time_slice(start + 20000);
	CHECK(safe.instance->call("short") == Variant(45));
	safe.run();
	const uint64_t took = OS::get_singleton()->get_ticks_usec() - start;
	CHECK(took >= 20000);
	CHECK(took < 200000); // It stops within a quantum of the deadline: a wide margin for a busy machine.
	CHECK(int(safe.instance->get("turns")) > 1000);
	// The slice is spent: nothing more runs in it, however short.
	ERR_PRINT_OFF;
	CHECK(safe.instance->call("short").get_type() == Variant::NIL);
	ERR_PRINT_ON;
	CHECK(GDScriptSafeMode::end_time_slice());

	// Many short entries share one slice: each alone would never reach the clock.
	GDScriptSafeMode::begin_time_slice(OS::get_singleton()->get_ticks_usec() + 5000);
	int answered = 0;
	ERR_PRINT_OFF;
	for (int i = 0; i < 2000000 && safe.instance->call("short").get_type() != Variant::NIL; i++) {
		answered++;
	}
	ERR_PRINT_ON;
	CHECK(answered > 0);
	CHECK(answered < 2000000);
	CHECK(GDScriptSafeMode::end_time_slice());

	// A new slice, and without one the count budget again.
	GDScriptSafeMode::begin_time_slice(OS::get_singleton()->get_ticks_usec() + 1000000);
	CHECK(safe.instance->call("short") == Variant(45));
	CHECK_FALSE(GDScriptSafeMode::end_time_slice());
	CHECK(safe.instance->call("short") == Variant(45));
	safe.run(); // Ends by the count.
	CHECK(safe.instance->call("short") == Variant(45));
}

// The workloads of the benchmark below, small. `n` scales every loop.
static const char *const SAFE_WORKLOADS_SCRIPT = R"(extends RefCounted

signal tick(n: int)

class Entity:
	var pos: Vector2 = Vector2.ZERO
	var vel: Vector2 = Vector2(1.5, -0.5)
	var hp: int = 100
	func step(dt: float) -> void:
		pos += vel * dt
		if pos.x > 100.0 or pos.x < -100.0:
			vel.x = -vel.x
		if pos.y > 100.0 or pos.y < -100.0:
			vel.y = -vel.y
	func hurt(amount: int) -> bool:
		hp -= amount
		if hp <= 0:
			hp = 100
			return true
		return false

func add(a, b):
	return a + b

func add_typed(a: int, b: int) -> int:
	return a + b

# The loop of the trial's benchmark: nothing has a type.
func untyped_calls(n):
	var total = 0
	var list = []
	for i in n * 15:
		total = add(total, i % 7)
		if i % 100 == 0:
			list.append(total)
	return total + list.size()

func typed_math(n: int) -> int:
	var total: int = 0
	var x: float = 0.0
	var i: int = 0
	while i < n * 30:
		total += (i & 15) * 3
		x = x * 0.5 + float(i & 7)
		if total > 1000000:
			total -= 1000000
		i += 1
	return total + int(x)

func typed_calls(n: int) -> int:
	var total: int = 0
	for i: int in n * 15:
		total = add_typed(total, i & 7)
	return total

func containers(n: int) -> int:
	var list: Array[int] = []
	var table: Dictionary = {}
	var total: int = 0
	for i: int in n * 4:
		list.append(i & 255)
		table[i & 127] = i
		total += table.get(i & 63, 0)
		if list.size() > 64:
			total += list[i & 63]
			list.clear()
	var text: String = ""
	for i: int in n:
		text = "item" + str(i & 1023)
		total += text.length() + text.find("m")
	return total

func math_utils(n: int) -> float:
	var acc: float = 0.0
	var v: Vector2 = Vector2(1.0, 0.0)
	for i: int in n * 10:
		var t: float = float(i) * 0.001
		acc += sin(t) * absf(cos(t)) + clampf(t, 0.0, 1.0) + lerpf(0.0, 1.0, 0.5)
		v = v.rotated(0.01) * 0.9999
		acc += v.x + minf(v.y, 0.5)
	return snappedf(acc, 0.001)

func objects(n: int) -> int:
	var list: Array[Entity] = []
	for i: int in 200:
		var e := Entity.new()
		e.vel = Vector2(float(i & 7), 1.0)
		list.append(e)
	var deaths: int = 0
	for turn: int in n / 40:
		for e: Entity in list:
			e.step(0.016)
			if e.hurt(1):
				deaths += 1
			e.hp += 0
	return deaths

func game_api(n: int, api) -> int:
	var total: int = 0
	var plus_one := func(v: int) -> int: return v + 1
	for i: int in n * 5:
		total += api.value_of(i & 3)
		total = plus_one.call(total) & 0xffff
	var seen := [0]
	var count := func(v: int): seen[0] += v
	tick.connect(count)
	for i: int in n * 2:
		tick.emit(1)
	tick.disconnect(count)
	return total + seen[0]

# The worst case for a call on an object the game handed in: two of them take turns at one place in the code.
func two_apis(n: int, api, other) -> int:
	var apis = [api, other]
	var total: int = 0
	for i: int in n * 5:
		total += apis[i & 1].value_of(i & 3)
	return total & 0xffff
)";

static const char *const SAFE_WORKLOAD_NAMES[] = { "untyped_calls", "typed_math", "typed_calls", "containers", "math_utils", "objects", "game_api", "two_apis" };

struct SafeWorkloads {
	Ref<GDScript> api_script;
	Ref<RefCounted> api;
	Ref<RefCounted> other_api;
	SafeRun run;

	SafeWorkloads(bool p_safe) :
			run(SAFE_WORKLOADS_SCRIPT, p_safe, int64_t(1) << 40) {
		api_script = _plain_script("extends RefCounted\nfunc value_of(i):\n\treturn i + 1\n");
		api.instantiate();
		api->set_script(api_script);
		other_api.instantiate();
		other_api->set_script(api_script);
		if (p_safe && run.error == OK) {
			run.script->safe_mode_grant(api.ptr());
			run.script->safe_mode_grant(other_api.ptr());
		}
	}

	Variant call(const char *p_name, int p_n) {
		if (String(p_name) == "two_apis") {
			return run.instance->call(p_name, p_n, api, other_api);
		}
		return String(p_name) == "game_api" ? run.instance->call(p_name, p_n, api) : run.instance->call(p_name, p_n);
	}
};

TEST_CASE("[Modules][GDScript][SafeMode] Every level gives the answers of a normal script") {
	const int before = GDScriptSafeMode::get_level();
	SafeWorkloads normal(false);
	REQUIRE(normal.run.error == OK);
	SafeRun normal_language(SAFE_LANGUAGE_SCRIPT, false);
	REQUIRE(normal_language.error == OK);
	const String expected_language = normal_language.run().stringify();

	for (int level = 0; level < GDScriptSafeMode::LEVEL_MAX; level++) {
		GDScriptSafeMode::set_level(level);
		CAPTURE(level);
		SafeWorkloads safe(true);
		REQUIRE(safe.run.error == OK);
		for (const char *name : SAFE_WORKLOAD_NAMES) {
			CAPTURE(name);
			const Variant expected = normal.call(name, 300);
			const Variant got = safe.call(name, 300);
			CHECK(expected.get_type() != Variant::NIL);
			CHECK_MESSAGE(got == expected, vformat("%s instead of %s", got.stringify(), expected.stringify()));
		}
		SafeRun language(SAFE_LANGUAGE_SCRIPT, true);
		REQUIRE(language.error == OK);
		CHECK(language.instance->call("run").stringify() == expected_language);
	}
	GDScriptSafeMode::set_level(before);
}

// Skipped unless asked for with `--no-skip`. `SAFE_BENCH=normal` runs the workloads without safe mode, any other value
// with it, at the level `GDSCRIPT_SAFE_LEVEL` names (the last one if it names none). `SAFE_BENCH=slice` adds a time slice.
TEST_CASE("[Modules][GDScript][SafeMode][Bench] Workloads" * doctest::skip()) {
	const bool safe = OS::get_singleton()->get_environment("SAFE_BENCH") != "normal";
	SafeWorkloads workloads(safe);
	REQUIRE(workloads.run.error == OK);
	if (OS::get_singleton()->get_environment("SAFE_BENCH") == "slice") {
		// What a time slice costs on the way: one that never ends.
		GDScriptSafeMode::begin_time_slice(UINT64_MAX);
	}
	String json;
	for (const char *name : SAFE_WORKLOAD_NAMES) {
		// A short run first, which fills the caches of the instructions, then the better of two.
		REQUIRE(workloads.call(name, 1000).get_type() != Variant::NIL);
		double best = 1e30;
		for (int i = 0; i < 2; i++) {
			const uint64_t start = OS::get_singleton()->get_ticks_usec();
			const Variant result = workloads.call(name, 100000);
			best = MIN(best, (OS::get_singleton()->get_ticks_usec() - start) / 1000.0);
			REQUIRE(result.get_type() != Variant::NIL);
		}
		json += vformat("%s\"%s\": %f", json.is_empty() ? "" : ", ", name, best);
	}
	print_line("BENCH {" + json + "}");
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
