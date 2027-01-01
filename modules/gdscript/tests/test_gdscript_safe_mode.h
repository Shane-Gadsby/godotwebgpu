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
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "scene/main/node.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#include "modules/gdscript/gdscript.h"
#include "modules/gdscript/gdscript_byte_codegen.h"
#include "modules/gdscript/gdscript_formatter.h"
#include "modules/gdscript/gdscript_safe_grants.h"
#include "modules/gdscript/gdscript_safe_guard.h"
#include "modules/gdscript/gdscript_safe_mode.h"
#include "modules/gdscript/gdscript_tokenizer_buffer.h"

namespace GDScriptTests {

// The engine's names (OS, Node...) are there for the scripts without safe mode.
static void _init_safe_mode_language() {
	if (!GDScriptLanguage::get_singleton()->get_global_map().has("OS")) {
		GDScriptLanguage::get_singleton()->init();
	}
}

// Inner classes of a script, at every depth.
static void _collect_subclasses(const Ref<GDScript> &p_script, Vector<Ref<GDScript>> &r_classes) {
	for (const KeyValue<StringName, Ref<GDScript>> &E : p_script->get_subclasses()) {
		r_classes.push_back(E.value);
		_collect_subclasses(E.value, r_classes);
	}
}

// Releases a script a test is done with. A script that names itself or its inner classes (`Child.new()` in `Child`) is a
// reference cycle, and clearing the outer script leaves the inner ones to hold themselves.
static void _clear_script(const Ref<GDScript> &p_script) {
	Vector<Ref<GDScript>> classes;
	_collect_subclasses(p_script, classes);
	p_script->clear();
	for (const Ref<GDScript> &inner : classes) {
		inner->clear();
	}
}

struct SafeRun {
	Ref<GDScript> script;
	Error error = OK;
	Ref<RefCounted> instance;

	SafeRun(const String &p_source, bool p_safe, int64_t p_budget = GDScriptSafeMode::DEFAULT_BUDGET, const String &p_path = String(), bool p_guard = false) {
		_init_safe_mode_language();
		script.instantiate();
		if (p_safe) {
			Ref<GDScriptSafeGuard> guard;
			if (p_guard) {
				GDScriptSafeGuard::Limits limits;
				limits.frame_budget_usec = limits.spike_usec = UINT64_MAX / 4;
				guard.instantiate();
				guard->setup("bench", limits);
			}
			script->set_safe_mode(p_budget, guard);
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

	~SafeRun() {
		// Deferred calls and deferred connections still queued hold the instance, and would run cleared functions.
		MessageQueue::get_singleton()->flush();
		// A lambda connected to one of the instance's own signals keeps the instance: a cycle nothing else breaks.
		if (instance.is_valid()) {
			List<Object::Connection> connections;
			instance->get_all_signal_connections(&connections);
			for (const Object::Connection &c : connections) {
				c.signal.get_object()->disconnect(c.signal.get_name(), c.callable);
			}
		}
		instance.unref();
		if (script.is_valid()) {
			_clear_script(script);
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
		// `Object.new()` returned by the escape is nobody's to free but ours.
		Object *made = got.get_type() == Variant::OBJECT ? got.get_validated_object() : nullptr;
		if (made && made->get_class_name() == SNAME("Object")) {
			memdelete(made);
		}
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

// The stand-ins (gdscript_safe_grants.h) one safe script is handed: the only way it reaches an object of the game's.
struct TestGrants {
	Ref<GDScriptSafeGrants> grants;
	int count = 0;

	TestGrants(const Ref<GDScript> &p_script) {
		grants.instantiate();
		grants->add_script(p_script.ptr());
	}
	Variant give(Object *p_object) {
		const StringName name = vformat("granted_%d", count++);
		REQUIRE(grants->grant(name, p_object) == OK);
		return grants->get_proxy(name);
	}
	~TestGrants() {
		grants->revoke_all();
	}
};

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
	_check_escape("var n = Node.new()\nvar c = n.get_class()\nn.free()\nreturn c");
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
	_check_escape("var a = A.new()\na.free()\nreturn true", Variant(), nullptr, "class A extends Node:\n\tpass\n");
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
		grants->revoke_all(); // The connected lambda keeps the script's instance.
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

TEST_CASE("[Modules][GDScript][SafeMode] A granted method is looked at on every call from one place") {
	const Ref<GDScript> first_script = _plain_script("extends RefCounted\nfunc ping():\n\treturn \"first\"\nfunc _secret():\n\treturn \"secret\"\n");
	const Ref<GDScript> second_script = _plain_script("extends RefCounted\nfunc other():\n\treturn \"second\"\n");
	const Ref<GDScript> changed_script = _plain_script("extends RefCounted\nfunc added():\n\treturn \"added\"\nfunc _secret():\n\treturn \"secret\"\n");
	Ref<RefCounted> first;
	first.instantiate();
	first->set_script(first_script);
	Ref<RefCounted> second;
	second.instantiate();
	second->set_script(second_script);

	GrantedRun run(
			"extends RefCounted\n"
			"var api\n"
			"func ping(o):\n\treturn o.ping()\n"
			"func added(o):\n\treturn o.added()\n"
			"func secret(o):\n\treturn o._secret()\n",
			first.ptr());
	REQUIRE(run.grants->grant("second", second.ptr()) == OK);
	const Variant stand_in = run.grants->get_proxy("api");
	const Variant second_stand_in = run.grants->get_proxy("second");
	const Ref<GDScriptSafeProxy> proxy = run.grants->get_proxy("api");

	CHECK(run.call("ping", stand_in) == "first");
	// What one object was allowed says nothing of another at the same place.
	CHECK(run.call("ping", second_stand_in).get_type() == Variant::NIL);
	CHECK_FALSE(run.grants->get_proxy("second")->has_granted_method("ping"));
	CHECK(run.call("ping", stand_in) == "first");
	CHECK(run.call("secret", stand_in).get_type() == Variant::NIL);
	CHECK_FALSE(proxy->has_granted_method("_secret"));

	// The object's script is changed while it is granted: what it no longer declares is refused, what it gained is not.
	const Callable taken = proxy->get("ping");
	CHECK(taken.is_valid());
	first->set_script(changed_script);
	CHECK(run.call("ping", stand_in).get_type() == Variant::NIL);
	CHECK_FALSE(proxy->has_granted_method("ping"));
	CHECK_FALSE(taken.is_valid());
	CHECK(run.call("added", stand_in) == "added");
	CHECK(run.call("secret", stand_in).get_type() == Variant::NIL);
	CHECK_FALSE(proxy->has_granted_method("_secret"));
	first->set_script(first_script);
	CHECK(run.call("ping", stand_in) == "first");

	// Revoked: the same place, with the stand-in the script was allowed to call a moment ago.
	run.grants->revoke("api");
	CHECK(run.call("ping", stand_in).get_type() == Variant::NIL);
	CHECK_FALSE(proxy->has_granted_method("ping"));
}

TEST_CASE("[Modules][GDScript][SafeMode] Arguments that are not plain values are still converted") {
	const Ref<GDScript> script = _plain_script(
			"extends RefCounted\n"
			"func add(n, bytes):\n"
			"\tbytes.append(n)\n"
			"func is_me(n, me):\n"
			"\treturn me == self\n");
	Ref<RefCounted> object;
	object.instantiate();
	object->set_script(script);
	// The first argument of each call is a plain value, the second is not.
	GrantedRun run(
			"extends RefCounted\n"
			"var api\n"
			"func run():\n"
			"\tvar mine = PackedByteArray([1])\n"
			"\tapi.add(2, mine)\n"
			"\treturn [api.is_me(2, api), mine.size()]\n",
			object.ptr());
	CHECK(run.call("run") == Variant(Array{ true, 1 }));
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
		// Held in a static, not a local the lambda captures: that would be an array holding itself, which nothing frees.
		"keep.append(func(): keep[0].call())\nkeep[0].call()\nwhile true:\n\tpass",
		// Task 805p: where loop turns and calls are what is counted, these are the ways to spend time without a turn.
		"while true:\n\tcontinue",
		"for i in 1000000000000:\n\tcontinue",
		"var i: int = 0\nwhile i >= 0:\n\ti += 1",
		"for i: int in 1000000000000:\n\tif i > 5:\n\t\tcontinue",
		"fib(60)",
		"fib_typed(60)",
		"keep.append(func(n): return 1 if n < 2 else keep[0].call(n - 1) + keep[0].call(n - 2))\nkeep[0].call(60)",
		"for x in forever():\n\tpass",
		"return range(1000).map(func(_x): \n\twhile true:\n\t\tpass)",
		"run()\nrun()",
	};
	for (const char *body : bodies) {
		const String source = _safe_body(body, false, "static var keep = []\n") + "func fine():\n\treturn 5\n"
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
	// Loop turns and calls are what is counted: the caller can finish the line it was on, and cannot start another turn.
	CHECK(int(caught.instance->get("rounds")) <= 1);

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
			TestGrants grants(safe.script);
			const Variant a = grants.give(handed_in.ptr());
			// Twice: the second time the code has seen every entry before.
			for (int pass = 0; pass < 2; pass++) {
				ERR_PRINT_OFF;
				const Variant returned = safe.instance->call("run", a, other);
				ERR_PRINT_ON;
				CHECK(returned.get_type() == Variant::NIL);
				CHECK(Array(safe.instance->get("got")).size() == expected * (pass + 1));
				CHECK(int(other->get("value")) == 1);
				CHECK(int(handed_in->get("value")) == 1);
			}
		}
	}

	// Objects the game handed in take turns at one place in the code: that one was let through says nothing of the next,
	// even with the same script, and whether each one was handed in is asked every time.
	{
		Ref<RefCounted> third;
		third.instantiate();
		third->set_script(api_script);
		SafeRun safe("extends RefCounted\nvar got = []\nfunc run(list):\n\tfor o in list:\n\t\tgot.append(o.greet())\n\treturn got.size()\n", true);
		REQUIRE(safe.error == OK);
		TestGrants grants(safe.script);
		const Variant a = grants.give(handed_in.ptr());
		const Variant c = grants.give(third.ptr());
		const Array list = { a, c, a, c, other, a };
		CHECK(safe.run(list).get_type() == Variant::NIL);
		CHECK(Array(safe.instance->get("got")).size() == 4);
		const Array allowed = { c, a, c };
		CHECK(safe.run(allowed) == Variant(7));
	}
	// The same script on objects of two engine classes: what the engine gives the second, its script does not.
	{
		Ref<GDScript> wide_script = _plain_script("extends Object\nfunc get_reference_count():\n\treturn 5\nfunc greet():\n\treturn 1\n");
		Object *plain = memnew(Object);
		plain->set_script(wide_script);
		Ref<RefCounted> counted;
		counted.instantiate();
		counted->set_script(wide_script);
		SafeRun safe("extends RefCounted\nvar got = []\nfunc run(list):\n\tfor o in list:\n\t\tgot.append(o.get_reference_count())\n\treturn got.size()\n", true);
		REQUIRE(safe.error == OK);
		TestGrants grants(safe.script);
		const Variant wide = grants.give(plain);
		const Array list = { wide, wide, grants.give(counted.ptr()) };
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
		TestGrants grants(safe.script);
		CHECK(safe.run(grants.give(node)) == Variant("hello"));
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
#ifdef TOOLS_ENABLED
		// A template refuses this at compile time, with or without safe mode: only the editor registers Object's _iter_get().
		"var t: Object = o\nvar out\nfor x in t:\n\tout = x\nreturn out",
#endif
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
		TestGrants grants(safe.script);
		const Variant stand_in = grants.give(victim.ptr());
		CHECK(safe.run(stand_in).get_type() == Variant::NIL);
		CHECK(int(victim->get("value")) == 1);
		List<Object::Connection> connections;
		victim->get_signal_connection_list("changed", &connections);
		CHECK(connections.size() == 1); // The stand-in's own relay.
		connections.clear();
		stand_in.get_validated_object()->get_signal_connection_list("changed", &connections);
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
struct SafeMod {
	Ref<GDScriptSafeGuard> guard;
	Ref<GDScript> script;
	Ref<RefCounted> instance;

	SafeMod(const String &p_source, uint64_t p_spike_usec) {
		_init_safe_mode_language();
		GDScriptSafeGuard::Limits limits = _lenient();
		limits.spike_usec = p_spike_usec;
		guard.instantiate();
		guard->setup("test mod", limits);
		script.instantiate();
		// A count budget that the time runs out long before.
		script->set_safe_mode(int64_t(1) << 50, guard);
		script->set_source_code(p_source);
		CHECK(script->reload() == OK);
		instance.instantiate();
		instance->set_script(script);
	}

	// How long `run` took, in usec.
	uint64_t time(const Variant &p_arg = Variant()) {
		const uint64_t start = OS::get_singleton()->get_ticks_usec();
		ERR_PRINT_OFF;
		if (p_arg.get_type() == Variant::NIL) {
			instance->call("run");
		} else {
			instance->call("run", p_arg);
		}
		ERR_PRINT_ON;
		return OS::get_singleton()->get_ticks_usec() - start;
	}
};

TEST_CASE("[Modules][GDScript][SafeMode] A mod's time in a frame ends its scripts, finely") {
	// Turns that are cheap, turns that are dear, and calls with no loop at all.
	const char *const endless[] = {
		"extends RefCounted\nfunc run():\n\tvar t = 0\n\twhile true:\n\t\tt += 1\n",
		"extends RefCounted\nfunc run():\n\twhile true:\n\t\tvar s = \"ab\".repeat(100000)\n",
		"extends RefCounted\nfunc spin(n):\n\tif n > 0:\n\t\tspin(n - 1)\n\t\tspin(n - 1)\nfunc run():\n\tspin(60)\n",
	};
	for (const char *source : endless) {
		INFO(source);
		SafeMod mod(source, 5000);
		const uint64_t usec = mod.time();
		CHECK(mod.guard->is_disabled());
		CHECK(usec >= 4000);
		CHECK(usec < 50000);
		// Disabled: nothing of it runs again.
		CHECK(mod.time() < 1000);
	}
}

TEST_CASE("[Modules][GDScript][SafeMode] A mod is charged its own time, whoever calls it") {
	// The inner mod works for longer than the outer one may in a whole frame.
	SafeMod inner("extends RefCounted\nfunc work():\n\tvar t = 0\n\tfor i in 3000000:\n\t\tt += 1\n\treturn t\n", 60'000'000);
	SafeMod outer("extends RefCounted\nfunc run(o):\n\to.work()\n\tfor i in 10000:\n\t\tpass\n\tvar u = o.work()\n\tfor i in 10000:\n\t\tpass\n", 25000);
	TestGrants grants(outer.script);
	const uint64_t usec = outer.time(grants.give(inner.instance.ptr()));
	// The control: the two calls took more than the outer mod's time.
	CHECK(usec > 30000);
	CHECK_FALSE(outer.guard->is_disabled());
	CHECK_FALSE(inner.guard->is_disabled());

	// And the inner mod's limit is its own too.
	SafeMod slow("extends RefCounted\nfunc work():\n\twhile true:\n\t\tpass\n", 5000);
	CHECK(outer.time(grants.give(slow.instance.ptr())) < 100000);
	CHECK(slow.guard->is_disabled());
	CHECK_FALSE(outer.guard->is_disabled());
}

TEST_CASE("[Modules][GDScript][SafeMode] Threads may run one safe function") {
	// What the guards remember, and the guard itself, shared by threads.
	SafeMod mod("extends RefCounted\nclass A:\n\tfunc v():\n\t\treturn 1\nclass B:\n\tfunc v():\n\t\treturn 2\nfunc run():\n\tvar list: Array = [A.new(), B.new()]\n\tvar total = 0\n\tfor i in 20000:\n\t\ttotal += list[i % 2].v()\n\treturn total\n", 60'000'000);
	struct Job {
		Ref<RefCounted> instance;
		SafeNumeric<uint32_t> right;
		static void run(void *p_job) {
			Job *job = static_cast<Job *>(p_job);
			for (int i = 0; i < 20; i++) {
				if (job->instance->call("run") == Variant(30000)) {
					job->right.increment();
				}
			}
		}
	};
	Job job;
	job.instance = mod.instance;
	Thread threads[4];
	for (Thread &thread : threads) {
		thread.start(&Job::run, &job);
	}
	for (Thread &thread : threads) {
		thread.wait_to_finish();
	}
	CHECK(job.right.get() == 80);
	CHECK_FALSE(mod.guard->is_disabled());
}

// Run in a release build too (`scons target=template_release tests=yes`): there the VM leaves its checks out, and a safe
// function runs in a second copy of the loop that keeps them. Without that copy each of these carries on, or faults.
TEST_CASE("[Modules][GDScript][SafeMode] Release safety: a safe function ends at the first failure, in every build") {
	const char *const failures[] = {
		// A value of the wrong type never enters a typed slot, and the function goes no further.
		"var v: Variant = [1]\nvar n: int = v\nreturn \"carried on\"",
		"var v: Variant = \"text\"\nvar n: int = v\nreturn \"carried on\"",
		"var v: Variant = 5\nvar a: Array[int] = v\nreturn \"carried on\"",
		"var v: Variant = 5\nvar d: Dictionary[int, int] = v\nreturn \"carried on\"",
		// A call or an access that fails ends the function.
		"var o: Variant = null\no.foo()\nreturn \"carried on\"",
		"var a = [1]\nvar x = a[5]\nreturn \"carried on\"",
		"var a: Array[int] = [1]\nvar i := 5\nvar x := a[i]\nreturn \"carried on\"",
		"var a: Array[int] = [1]\nvar i := 5\na[i] = 2\nreturn \"carried on\"",
		"var s = \"ab\"\ns.no_such_method()\nreturn \"carried on\"",
		"var n: Variant = 1\nvar x = n + Vector2()\nreturn \"carried on\"",
		// Integer division and modulo by zero are errors, not faults.
		"var a := 5\nvar b := 0\nvar c = a / b\nreturn \"carried on\"",
		"var a := 5\nvar b := 0\nvar c = a % b\nreturn \"carried on\"",
		"var a: Variant = 5\nvar b: Variant = 0\nfor i in 3:\n\tvar c = a / b\nreturn \"carried on\"",
		"var a: Variant = 5\nvar b: Variant = 0\nfor i in 3:\n\tvar c = a % b\nreturn \"carried on\"",
		"var a := Vector2i(5, 5)\nvar b := Vector2i()\nvar c = a / b\nreturn \"carried on\"",
		// The one quotient that does not fit: WebAssembly traps on it (GCC's x86 builds wrap), so it is an error.
		"var a := -9223372036854775807 - int(\"1\")\nvar b := int(\"-1\")\nvar c = a / b\nreturn \"carried on\"",
		"var a: Variant = -9223372036854775807 - int(\"1\")\nvar b: Variant = int(\"-1\")\na /= b\nreturn \"carried on\"",
	};
	for (const char *body : failures) {
		const String source = _safe_body(body, false);
		INFO(source);
		SafeRun run(source, true);
		REQUIRE(run.error == OK);
		const Variant result = run.run();
		CHECK(result != Variant("carried on"));
		// The script still works afterwards.
		SafeRun again("extends RefCounted\nfunc run():\n\treturn 1\n", true);
		CHECK(int(again.run()) == 1);
	}

	// A typed return of the wrong type ends the function that returns it.
	SafeRun typed_return("extends RefCounted\nfunc f() -> int:\n\tvar v: Variant = \"x\"\n\treturn v\nfunc run():\n\tvar n = f()\n\treturn typeof(n)\n", true);
	REQUIRE(typed_return.error == OK);
	const Variant returned = typed_return.run();
	CHECK((returned.get_type() == Variant::NIL || int(returned) == Variant::INT));

	// And the normal arithmetic is as it was.
	SafeRun sums("extends RefCounted\nfunc run():\n\tvar a := 17\n\tvar b := 5\n\tvar c: Variant = -a\n\treturn [a / b, a % b, c / b, c % b, Vector2i(a, a) / b, -9223372036854775807 / int(\"-1\")]\n", true);
	REQUIRE(sums.error == OK);
	const Array got = sums.run();
	REQUIRE(got.size() == 6);
	CHECK(got[0] == Variant(3));
	CHECK(got[1] == Variant(2));
	CHECK(got[2] == Variant(-3));
	CHECK(got[3] == Variant(-2));
	CHECK(got[4] == Variant(Vector2i(3, 3)));
	CHECK(got[5] == Variant(int64_t(9223372036854775807)));
}

// No budget can stop one call once it has started, so a safe script is refused a call that would make much from little.
// Each is just past its limit: without the cap it succeeds and the script carries on.
TEST_CASE("[Modules][GDScript][SafeMode] A builtin call that would make something very large is refused") {
	const char *const refused[] = {
		"\"a\".repeat(5000000)",
		"var s := \"a\"\ns.repeat(5000000)",
		"var s: Variant = \"a\"\ns.repeat(5000000)",
		"\"a\".lpad(5000000)",
		"\"a\".rpad(5000000)",
		"\"1\".pad_zeros(5000000)",
		"\"1\".pad_decimals(5000000)",
		"var s := \"a\".repeat(3000000)\ns.insert(0, s)",
		"var s := \"a\".repeat(3000)\ns.replace(\"a\", s)",
		"var s := \"\\n\".repeat(3000)\ns.indent(s)",
		"var s := \"{0}\".repeat(2000)\ns.format([\"a\".repeat(3000)])",
		"var s := \"%\".repeat(2000)\ns.format({ \"k\": \"a\".repeat(3000) }, \"%_\")",
		"var p := PackedStringArray()\np.resize(2000)\n\"a\".repeat(3000).join(p)",
		"var s = \"a\".repeat(3000000)\nvar t = s + s",
		"var s := \"a\".repeat(3000000)\ns += s",
		"var f := \"%5000000d\"\nf % 1",
		"var a := []\na.resize(2000000)",
		"var a: Variant = []\na.resize(2000000)",
		"var a := PackedByteArray()\na.resize(2000000)",
		"var a := PackedFloat64Array()\na.resize(2000000)",
		"range(2000000)",
		"var a := []\na.resize(600000)\nvar b = a + a",
		"var a := []\na.resize(600000)\nvar b := []\nb.resize(600000)\nb.append_array(a)",
		"PackedByteArray([1, 2, 3]).decompress(20000000, 1)",
		"PackedByteArray([1, 2, 3]).decompress_dynamic(-1, 3)",
	};
	for (const char *body : refused) {
		const String source = _safe_body(String(body) + "\nreturn \"carried on\"", false);
		INFO(source);
		SafeRun run(source, true);
		REQUIRE(run.error == OK);
		CHECK(run.run() != Variant("carried on"));
	}
	// The same calls at an ordinary size run.
	SafeRun ordinary(
			"extends RefCounted\n"
			"func run():\n"
			"\tvar s := \"a\".repeat(10).lpad(20).rpad(30).pad_zeros(3)\n"
			"\ts = s.insert(0, \"b\").replace(\"b\", \"c\").indent(\"\\t\")\n"
			"\ts = \"{0} {x}\".format([\"a\"]) + \",\".join(PackedStringArray([s, s]))\n"
			"\tvar a := range(10)\n"
			"\ta.resize(20)\n"
			"\ta.append_array(a + a)\n"
			"\treturn \"carried on\"\n",
			true);
	REQUIRE(ordinary.error == OK);
	CHECK(ordinary.run() == Variant("carried on"));
}

// `packed["map"]` gives the method as a Callable in a normal script.
TEST_CASE("[Modules][GDScript][SafeMode] A name as a key takes no method of an array") {
	const char *const packed[] = { "PackedByteArray", "PackedInt32Array", "PackedInt64Array", "PackedFloat32Array", "PackedFloat64Array", "PackedStringArray", "PackedVector2Array", "PackedVector3Array", "PackedVector4Array", "PackedColorArray" };
	for (const char *type : packed) {
		const String declare = String("var a := ") + type + "()\n";
		_check_escape(declare + "var k: Variant = \"size\"\nreturn a[k]");
		_check_escape(declare + "var k: Variant = &\"size\"\nreturn a[k]");
		_check_escape(declare + "var ks = [\"resize\"]\nvar k = ks[0]\nreturn a[k]");
		_check_escape(declare + "var b: Variant = a\nvar ks = [\"size\"]\nreturn b[ks[0]]");
	}
}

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
	// What `run` is passed: the objects themselves, or their stand-ins in safe mode.
	Ref<GDScriptSafeGrants> grants;
	Variant api_arg;
	Variant other_arg;

	SafeWorkloads(bool p_safe, bool p_guard = false) :
			run(SAFE_WORKLOADS_SCRIPT, p_safe, int64_t(1) << 40, String(), p_guard) {
		api_script = _plain_script("extends RefCounted\nfunc value_of(i):\n\treturn i + 1\n");
		api.instantiate();
		api->set_script(api_script);
		other_api.instantiate();
		other_api->set_script(api_script);
		api_arg = api;
		other_arg = other_api;
		if (p_safe && run.error == OK) {
			grants.instantiate();
			grants->add_script(run.script.ptr());
			CHECK(grants->grant("game_api", api.ptr()) == OK);
			CHECK(grants->grant("other_game_api", other_api.ptr()) == OK);
			api_arg = grants->get_proxy("game_api");
			other_arg = grants->get_proxy("other_game_api");
		}
	}

	~SafeWorkloads() {
		if (grants.is_valid()) {
			grants->revoke_all();
		}
	}

	Variant call(const char *p_name, int p_n) {
		if (String(p_name) == "two_apis") {
			return run.instance->call(p_name, p_n, api_arg, other_arg);
		}
		return String(p_name) == "game_api" ? run.instance->call(p_name, p_n, api_arg) : run.instance->call(p_name, p_n);
	}
};

TEST_CASE("[Modules][GDScript][SafeMode] Safe scripts give the answers of a normal script") {
	SafeWorkloads normal(false);
	REQUIRE(normal.run.error == OK);
	SafeRun normal_language(SAFE_LANGUAGE_SCRIPT, false);
	REQUIRE(normal_language.error == OK);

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
	CHECK(language.instance->call("run").stringify() == normal_language.run().stringify());
}

// Skipped unless asked for with `--no-skip`. `SAFE_BENCH=normal` runs the workloads without safe mode, any other value
// with it; `SAFE_BENCH=guard` adds a mod's guard (its time budget) with limits that are never reached.
TEST_CASE("[Modules][GDScript][SafeMode] No object is turned into a RID") {
	// `get_rid` of an object the script was never handed to run would run unchecked.
	const Ref<GDScript> probe = _plain_script("extends RefCounted\nvar ran := 0\nfunc get_rid():\n\tran += 1\n\treturn rid_from_int64(5)\n");
	Ref<RefCounted> object;
	object.instantiate();
	object->set_script(probe);

	const char *const bodies[] = {
		"return RID(o)",
		"var r: RID = o\nreturn r",
		"return o as RID",
		"var a: Array[RID] = [o]\nreturn a",
		"return convert(o, TYPE_RID)",
		"var t = TYPE_RID\nreturn convert(o, t)",
		"return Array([o], TYPE_RID, &\"\", null)",
		"return Dictionary({o: 1}, TYPE_RID, &\"\", null, TYPE_NIL, &\"\", null)",
		"return Dictionary({1: o}, TYPE_NIL, &\"\", null, TYPE_RID, &\"\", null)",
	};
	int normal_runs = 0;
	for (const char *body : bodies) {
		const int before = object->get("ran");
		_check_escape(body, object);
		normal_runs += int(object->get("ran")) - before;
	}
	// Each ran once, in the script without safe mode.
	CHECK(normal_runs == int(std_size(bodies)));

	// What stays: conversions of plain values.
	SafeRun plain(_safe_body("return [convert(1, TYPE_FLOAT), Array([1], TYPE_INT, &\"\", null)]", false), true);
	REQUIRE(plain.error == OK);
	CHECK(plain.run().get_type() == Variant::ARRAY);
}

TEST_CASE("[Modules][GDScript][SafeMode] Compiled scripts are not loaded") {
	_init_safe_mode_language();
	const String source = "extends RefCounted\nfunc run():\n\treturn 1\n";
	const Vector<uint8_t> tokens = GDScriptTokenizerBuffer::parse_code_string(source, GDScriptTokenizerBuffer::COMPRESS_NONE);
	REQUIRE_FALSE(tokens.is_empty());
	for (const bool safe : { false, true }) {
		Ref<GDScript> script;
		script.instantiate();
		if (safe) {
			script->set_safe_mode(GDScriptSafeMode::DEFAULT_BUDGET);
		}
		script->set_binary_tokens_source(tokens);
		ERR_PRINT_OFF;
		const Error error = script->reload();
		ERR_PRINT_ON;
		CHECK(error == (safe ? ERR_UNAUTHORIZED : OK));
	}
}

TEST_CASE("[Modules][GDScript][SafeMode] Adding one element to a typed container keeps to the size limit") {
	// These take the fast route: the size is looked at by one instruction in front of the call.
	const String full = vformat("var a: Array[int] = []\na.resize(%d)\n", GDScriptSafeGuard::MAX_ELEMENTS);
	const String full_packed = vformat("var a: PackedByteArray = PackedByteArray()\na.resize(%d)\n", GDScriptSafeGuard::MAX_ELEMENTS);
	for (const String &build : { full, full_packed }) {
		for (const char *add : { "a.append(1)", "a.push_back(1)", "a.insert(0, 1)", "a.push_front(1)" }) {
			if (build == full_packed && String(add).contains("push_front")) {
				continue; // Not a method of a packed array.
			}
			const String body = build + add + "\nreturn a.size()";
			CAPTURE(body);
			SafeRun safe(_safe_body(body, false), true);
			REQUIRE(safe.error == OK);
			CHECK(safe.run().get_type() == Variant::NIL);
		}
	}
	// Up to the limit is fine, and so are locals, members and arguments.
	SafeRun fine(_safe_body(vformat("var a: Array[int] = []\na.resize(%d)\na.append(1)\nmember.append(2)\nadd(member)\nreturn a.size() + member.size()", GDScriptSafeGuard::MAX_ELEMENTS - 1), false, "var member: Array[int] = []\nfunc add(list: Array[int]):\n\tlist.push_back(3)\n"), true);
	REQUIRE(fine.error == OK);
	CHECK(fine.run() == Variant(GDScriptSafeGuard::MAX_ELEMENTS + 2));
}

// `[1]` held twice by an array, held twice by another, and so on: 2^levels leaves in `levels` small arrays.
static String _shared_array(const String &p_name, int p_levels) {
	return vformat("var %s = [1]\nfor i in %d:\n\t%s = [%s, %s]\n", p_name, p_levels, p_name, p_name, p_name);
}

TEST_CASE("[Modules][GDScript][SafeMode] One engine operation on containers that hold each other is cut short") {
	_init_safe_mode_language(); // The scripts here are made by hand: without it the case fails when run on its own.
	const String build = _shared_array("a", 23) + _shared_array("b", 23);
	// Each takes a fraction of a second on a desktop, but GitHub's Macs needed up to 3.8 s. That it was cut short is what `is_disabled()` checks.
	const uint64_t limit_usec = 15'000'000;
	const char *const operations[] = {
		"return str(a)",
		"return \"%s\" % [a]",
		"return hash(a) + 1",
		"return a.hash() + 1",
		"return a == b",
		"return b < a or true",
		"return [a].find(b) + 2",
		"return {a: 1}",
		"return a.duplicate(true).size()",
		"return a.duplicate_deep().size()",
		"var d = {1: a}\nreturn d == {1: b}",
	};
	for (const char *operation : operations) {
		CAPTURE(String(operation));
		// One refusal switches this guard off, so that it shows.
		GDScriptSafeGuard::Limits limits;
		limits.frame_budget_usec = limits.spike_usec = UINT64_MAX / 4;
		limits.max_refusals = 1;
		Ref<GDScriptSafeGuard> guard;
		guard.instantiate();
		guard->setup("walks", limits);
		Ref<GDScript> script = memnew(GDScript);
		script->set_safe_mode(GDScriptSafeMode::DEFAULT_BUDGET, guard);
		script->set_source_code(_safe_body(build + operation, false));
		REQUIRE(script->reload() == OK);
		Ref<RefCounted> instance;
		instance.instantiate();
		instance->set_script(script);
		const uint64_t start = OS::get_singleton()->get_ticks_usec();
		ERR_PRINT_OFF;
		instance->call("run");
		ERR_PRINT_ON;
		CHECK(OS::get_singleton()->get_ticks_usec() - start < limit_usec);
		CHECK(guard->is_disabled());
	}
	// In a loop whose instructions are not looked at, the next count of turns ends it.
	SafeRun looping(_safe_body(build + "var n := 0\nfor i in 1000000:\n\tstr(a)\n\tn += 1\nreturn n", false), true, GDScriptSafeMode::DEFAULT_BUDGET, String(), true);
	REQUIRE(looping.error == OK);
	const uint64_t loop_start = OS::get_singleton()->get_ticks_usec();
	const Variant turns = looping.run();
	CHECK(OS::get_singleton()->get_ticks_usec() - loop_start < limit_usec);
	CHECK((turns.get_type() == Variant::NIL || int64_t(turns) < 1000000));
	// The limit is the safe call's: nothing is left of it outside.
	CHECK(Variant::walk_left == INT64_MAX);

	// Large containers that hold nothing twice, compared many times over, are not refused.
	SafeRun large(_safe_body("var a = range(100000)\nvar b = a.duplicate()\nvar same = true\nfor i in 200:\n\tsame = same and a == b\nreturn same", false), true, GDScriptSafeMode::DEFAULT_BUDGET, String(), true);
	REQUIRE(large.error == OK);
	CHECK(large.run() == Variant(true));

	// The analyzer folds constants, with the same limit.
	String constants = "extends RefCounted\nconst A0 = [1]\n";
	for (int i = 1; i <= 23; i++) {
		constants += vformat("const A%d = [A%d, A%d]\n", i, i - 1, i - 1);
	}
	SafeRun folded(constants + "const S = str(A23)\n", true);
	CHECK(folded.error != OK);
}

TEST_CASE("[Modules][GDScript][SafeMode] A script that would take the compiler too deep is refused") {
	const String head = "extends RefCounted\nfunc run():\n\tvar a = 1\n";
	String elifs = head + "\tif a == 0:\n\t\tpass\n" + String("\telif a == 0:\n\t\tpass\n").repeat(5000);
	String constants = "extends RefCounted\n";
	for (int i = 0; i < 20000; i++) {
		constants += vformat("const C%d = C%d + 1\n", i, i + 1);
	}
	constants += "const C20000 = 1\n";
	String classes = "extends RefCounted\n";
	for (int i = 0; i < 2000; i++) {
		classes += vformat("class C%d extends C%d:\n\tpass\n", i, i + 1);
	}
	classes += "class C2000:\n\tpass\n";
	String blocks = head;
	for (int i = 0; i < 400; i++) {
		blocks += String("\t").repeat(i + 1) + "if a:\n";
	}
	blocks += String("\t").repeat(401) + "pass\n";

	const String deep[] = {
		head + "\treturn " + String("[").repeat(20000) + String("]").repeat(20000) + "\n",
		head + "\treturn " + String("(").repeat(50000) + "a" + String(")").repeat(50000) + "\n",
		head + "\treturn " + String("not ").repeat(20000) + "a\n",
		head + "\treturn a" + String(" + a").repeat(20000) + "\n",
		head + "\treturn a" + String(".x").repeat(20000) + "\n",
		head + "\tmatch a:\n\t\t" + String("[").repeat(20000) + String("]").repeat(20000) + ":\n\t\t\tpass\n",
		elifs,
		constants,
		classes,
		blocks,
		"extends RefCounted\n# " + String("x").repeat(GDScriptSafeMode::MAX_SOURCE_LENGTH) + "\n",
	};
	for (const String &source : deep) {
		CAPTURE(source.left(120));
		SafeRun safe(source, true);
		CHECK(safe.error != OK);
	}

	// What a large ordinary script needs is well inside.
	String ordinary = "extends RefCounted\n";
	for (int i = 0; i < 1000; i++) {
		ordinary += vformat("const C%d = %d\n", i, i);
	}
	ordinary += "func run():\n\tvar a = 1\n\tvar b = " + String("[").repeat(40) + String("]").repeat(40) + "\n\treturn a" + String(" + a").repeat(300) + " + C999\n";
	SafeRun fine(ordinary, true);
	REQUIRE(fine.error == OK);
	CHECK(fine.run() == Variant(1300));
}

TEST_CASE("[Modules][GDScript][SafeMode] An operand that names nothing is refused when compiled") {
	// What stands in for the release VM looking at each operand.
	const int constant = GDScriptFunction::ADDR_TYPE_CONSTANT << GDScriptFunction::ADDR_BITS;
	const int member = GDScriptFunction::ADDR_TYPE_MEMBER << GDScriptFunction::ADDR_BITS;
	CHECK(GDScriptByteCodeGenerator::safe_members_of_operand(4, 5, 0) == 0);
	CHECK(GDScriptByteCodeGenerator::safe_members_of_operand(5, 5, 0) == -1);
	CHECK(GDScriptByteCodeGenerator::safe_members_of_operand(constant | 1, 5, 2) == 0);
	CHECK(GDScriptByteCodeGenerator::safe_members_of_operand(constant | 2, 5, 2) == -1);
	CHECK(GDScriptByteCodeGenerator::safe_members_of_operand(member | 3, 5, 2) == 4);
	CHECK(GDScriptByteCodeGenerator::safe_members_of_operand(GDScriptFunction::ADDR_TYPE_MAX << GDScriptFunction::ADDR_BITS, 5, 2) == -1);
	CHECK(GDScriptByteCodeGenerator::safe_members_of_operand(-1, 5, 2) == -1);
}

TEST_CASE("[Modules][GDScript][SafeMode] A function that reads members does not run without them") {
	// The second member: the address of the first of none is null, which the VM notices by itself.
	SafeRun run("extends RefCounted\nvar a := 1\nvar b := 2\nfunc run():\n\treturn b\n", true);
	REQUIRE(run.error == OK);
	CHECK(run.run() == Variant(2));
	Callable::CallError error;
	ERR_PRINT_OFF;
	const Variant result = run.script->get_member_functions()["run"]->call(nullptr, nullptr, 0, error);
	ERR_PRINT_ON;
	CHECK(result.get_type() == Variant::NIL);
}

TEST_CASE("[Modules][GDScript][SafeMode] A divisor is looked at every time, not once") {
	// One instruction, first with operands it may remember how to divide, then with ones that must not reach that.
	for (const char *symbol : { "%", "/" }) {
		CAPTURE(symbol);
		SafeRun run(vformat("extends RefCounted\nfunc run(v):\n\tvar a = v[0]\n\tvar b = v[1]\n\treturn a %s b\n", symbol), true);
		REQUIRE(run.error == OK);
		const int64_t expected = String(symbol) == "%" ? 1 : 3;
		CHECK(run.run(Array{ 10, 3 }) == Variant(expected));
		CHECK(run.run(Array{ 10, 3 }) == Variant(expected));
		CHECK(run.run(Array{ 10, 0 }) == Variant());
		CHECK(run.run(Array{ INT64_MIN, -1 }) == (String(symbol) == "%" ? Variant(0) : Variant()));
		CHECK(run.run(Array{ 10, 3 }) == Variant(expected));
	}
}

TEST_CASE("[Modules][GDScript][SafeMode][Bench] Workloads" * doctest::skip()) {
	const bool safe = OS::get_singleton()->get_environment("SAFE_BENCH") != "normal";
	SafeWorkloads workloads(safe, OS::get_singleton()->get_environment("SAFE_BENCH") == "guard");
	REQUIRE(workloads.run.error == OK);
	// For counting instructions (callgrind): `SAFE_BENCH_ONLY` names one workload, `SAFE_BENCH_N` its size, run once.
	const String only = OS::get_singleton()->get_environment("SAFE_BENCH_ONLY");
	if (!only.is_empty()) {
		REQUIRE(workloads.call(only.utf8().get_data(), OS::get_singleton()->get_environment("SAFE_BENCH_N").to_int()).get_type() != Variant::NIL);
		return;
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
