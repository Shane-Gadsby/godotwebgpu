/**************************************************************************/
/*  gdscript_test_runner_suite.h                                          */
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

#include "../gdscript_analyzer.h"
#include "../gdscript_cache.h"
#include "../gdscript_parser.h"
#include "../gdscript_tokenizer_buffer.h"
#include "gdscript_test_runner.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "core/os/os.h"
#endif

namespace GDScriptTests {

class TestGDScriptCacheAccessor {
public:
	static bool has_shallow(String p_path) {
		return GDScriptCache::singleton->shallow_gdscript_cache.has(p_path);
	}

	static bool has_full(String p_path) {
		return GDScriptCache::singleton->full_gdscript_cache.has(p_path);
	}
};

// TODO: Handle some cases failing on release builds. See: https://github.com/godotengine/godot/pull/88452
#ifdef TOOLS_ENABLED
TEST_SUITE("[Modules][GDScript]") {
	TEST_CASE("Script compilation and runtime") {
		bool print_filenames = OS::get_singleton()->get_cmdline_args().find("--print-filenames") != nullptr;
		bool use_binary_tokens = OS::get_singleton()->get_cmdline_args().find("--use-binary-tokens") != nullptr;
		GDScriptTestRunner runner("modules/gdscript/tests/scripts", print_filenames, use_binary_tokens);
		int fail_count = runner.run_tests();
		INFO("Make sure `*.out` files have expected results.");
		REQUIRE_MESSAGE(fail_count == 0, "All GDScript tests should pass.");
	}
}
#endif // TOOLS_ENABLED

TEST_CASE("[Modules][GDScript] Load source code dynamically and run it") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> gdscript = memnew(GDScript);
	gdscript->set_source_code(R"(
extends RefCounted

func _init():
	set_meta("result", 42)
)");
	// A spurious `Condition "err" is true` message is printed (despite parsing being successful and returning `OK`).
	// Silence it.
	ERR_PRINT_OFF;
	const Error error = gdscript->reload();
	ERR_PRINT_ON;
	CHECK_MESSAGE(error == OK, "The script should parse successfully.");

	// Run the script by assigning it to a reference-counted object.
	Ref<RefCounted> ref_counted = memnew(RefCounted);
	ref_counted->set_script(gdscript);
	CHECK_MESSAGE(int(ref_counted->get_meta("result")) == 42, "The script should assign object metadata successfully.");
}

TEST_CASE("[Modules][GDScript] A project's own autoload hides an engine class the fork added") {
	GDScriptLanguage::get_singleton()->init();
	const String autoload_path = TestUtils::get_temp_path("gdscript_hidden_autoload.gd");
	{
		Ref<FileAccess> fa = FileAccess::open(autoload_path, FileAccess::ModeFlags::WRITE);
		fa->store_string("extends Node\nvar audio_music := 0.5\n");
		fa->close();
	}

	const String user_source = R"(
extends RefCounted

func test():
	return PlayerSettings.audio_music
)";

	// Without the autoload, PlayerSettings is the engine's singleton, which has no such member.
	CHECK(ClassDB::is_class_project_overridable("PlayerSettings"));
	CHECK(!ScriptServer::is_native_class_hidden("PlayerSettings"));
	{
		Ref<GDScript> gdscript = memnew(GDScript);
		gdscript->set_source_code(user_source);
		ERR_PRINT_OFF;
		const Error error = gdscript->reload();
		ERR_PRINT_ON;
		CHECK_MESSAGE(error != OK, "Without the project's autoload the engine's PlayerSettings has no audio_music.");
	}

	ProjectSettings::AutoloadInfo info;
	info.name = "PlayerSettings";
	info.path = autoload_path;
	info.is_singleton = true;
	ProjectSettings::get_singleton()->add_autoload(info);

	CHECK(ScriptServer::is_native_class_hidden("PlayerSettings"));
	CHECK(!GDScriptAnalyzer::native_class_visible("PlayerSettings"));
	CHECK_MESSAGE(GDScriptAnalyzer::class_exists("PlayerSettings"), "The engine's class itself is still registered.");
	{
		Ref<GDScript> gdscript = memnew(GDScript);
		gdscript->set_source_code(user_source);
		const Error error = gdscript->reload();
		CHECK_MESSAGE(error == OK, "With the project's autoload, PlayerSettings is the project's.");
	}

	ProjectSettings::get_singleton()->remove_autoload("PlayerSettings");
	CHECK(!ScriptServer::is_native_class_hidden("PlayerSettings"));
}

TEST_CASE("[Modules][GDScript] A compile error after a lambda leaves no function behind") {
	GDScriptLanguage::get_singleton()->init();

	// An autoload the analyzer knows (it is in the project settings) but the compiler cannot resolve (it is not a named
	// global yet): the analysis passes, the compilation fails, as with `--check-only` on a script that uses an autoload.
	const String autoload_path = TestUtils::get_temp_path("gdscript_lambda_leak_autoload.gd");
	{
		Ref<FileAccess> fa = FileAccess::open(autoload_path, FileAccess::ModeFlags::WRITE);
		fa->store_string("extends Node\nvar value := 1\n");
		fa->close();
	}
	ProjectSettings::AutoloadInfo info;
	info.name = "LambdaLeakAutoload";
	info.path = autoload_path;
	info.is_singleton = true;
	ProjectSettings::get_singleton()->add_autoload(info);

	// The profiler walks every live function, which makes it the public way to count them.
	const auto count_functions = []() {
		Vector<ScriptLanguage::ProfilingInfo> infos;
		infos.resize(1 << 17);
		return GDScriptLanguage::get_singleton()->profiling_get_accumulated_data(infos.ptrw(), infos.size());
	};

	const int before = count_functions();
	{
		Ref<GDScript> gdscript = memnew(GDScript);
		gdscript->set_source_code(R"(
extends RefCounted

func test():
	var callable := func(): return 1
	var inner := func(): return func(): return 2
	return LambdaLeakAutoload.value + callable.call() + inner.call().call()
)");
		ERR_PRINT_OFF;
		const Error error = gdscript->reload();
		ERR_PRINT_ON;
		CHECK_MESSAGE(error != OK, "The compiler cannot resolve the autoload, so the script does not compile.");
	}
	CHECK_MESSAGE(count_functions() == before, "The lambdas compiled before the error are freed with the failed function.");

	ProjectSettings::get_singleton()->remove_autoload("LambdaLeakAutoload");
}

TEST_CASE("[Modules][GDScript] A project's global class hides an engine class the fork added, and never one of official Godot") {
	GDScriptLanguage::get_singleton()->init();
	const String class_path = TestUtils::get_temp_path("gdscript_hidden_class.gd");
	{
		Ref<FileAccess> fa = FileAccess::open(class_path, FileAccess::ModeFlags::WRITE);
		fa->store_string("class_name SceneTransition\nextends RefCounted\nvar marker := 3\n");
		fa->close();
	}
	ScriptServer::add_global_class("SceneTransition", "RefCounted", "GDScript", class_path, false, false);
	CHECK(ScriptServer::is_native_class_hidden("SceneTransition"));
	CHECK(!ScriptServer::is_native_class_hidden("Node"));

	Ref<GDScript> gdscript = memnew(GDScript);
	gdscript->set_source_code(R"(
extends RefCounted

func test() -> int:
	var transition := SceneTransition.new()
	return transition.marker
)");
	const Error error = gdscript->reload();
	CHECK_MESSAGE(error == OK, "SceneTransition is the project's class, which is constructible and has a marker.");

	ScriptServer::remove_global_class("SceneTransition");
	CHECK(!ScriptServer::is_native_class_hidden("SceneTransition"));
}

TEST_CASE("[Modules][GDScript] Loading keeps ResourceCache and GDScriptCache in sync") {
	GDScriptLanguage::get_singleton()->init();
	const String path = TestUtils::get_temp_path("gdscript_load_test.gd");

	{
		Ref<FileAccess> fa = FileAccess::open(path, FileAccess::ModeFlags::WRITE);
		fa->store_string("extends Node\n");
		fa->close();
	}

	CHECK(!ResourceCache::has(path));
	CHECK(!TestGDScriptCacheAccessor::has_shallow(path));
	CHECK(!TestGDScriptCacheAccessor::has_full(path));

	Ref<GDScript> loaded = ResourceLoader::load(path);

	CHECK(ResourceCache::has(path));
	CHECK(!TestGDScriptCacheAccessor::has_shallow(path));
	CHECK(TestGDScriptCacheAccessor::has_full(path));
}

#ifdef DEBUG_ENABLED
TEST_CASE("[Modules][GDScript] Reloading scripts leaves those exported without source alone") {
	GDScriptLanguage::get_singleton()->init();

	// As GDScriptCache loads a script from an exported game: tokens, and a path whose source file does not exist.
	Ref<GDScript> exported;
	exported.instantiate();
	exported->set_path("res://gdscript_exported_without_source.gd", true);
	exported->set_binary_tokens_source(GDScriptTokenizerBuffer::parse_code_string("extends RefCounted\nstatic var counter = 1\n", GDScriptTokenizerBuffer::COMPRESS_NONE));
	ERR_PRINT_OFF;
	REQUIRE(exported->reload() == OK);
	ERR_PRINT_ON;
	exported->set(SNAME("counter"), 5);

	ErrorDetector detector;
	GDScriptLanguage::get_singleton()->reload_scripts({ exported });
	CHECK_FALSE(detector.has_error);
	CHECK(exported->is_script_valid());
	CHECK(int(exported->get(SNAME("counter"))) == 5);

	// A script that has its source is still reloaded.
	const String path = TestUtils::get_temp_path("gdscript_reload_with_source.gd");
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	file->store_string("extends RefCounted\nconst VALUE = 1\n");
	file->close();
	Ref<GDScript> with_source = ResourceLoader::load(path);
	REQUIRE(with_source.is_valid());
	file = FileAccess::open(path, FileAccess::WRITE);
	file->store_string("extends RefCounted\nconst VALUE = 2\n");
	file->close();
	GDScriptLanguage::get_singleton()->reload_scripts({ with_source });
	REQUIRE(with_source->get_constants().has("VALUE"));
	CHECK(int(with_source->get_constants()["VALUE"]) == 2);
}
#endif // DEBUG_ENABLED

// `member_default_values_cache` holds the exported `Array[Self]` default, which holds the script.
TEST_CASE("[Modules][GDScript] A script typing exported containers with itself is released") {
	GDScriptLanguage::get_singleton()->init();
	// Started a second time, as after the script tests above: the cache finish() closed must be usable again, or the script is
	// never removed from it and nothing below can be released.
	GDScriptLanguage::get_singleton()->finish();
	GDScriptLanguage::get_singleton()->init();
	for (const String extension : { "gd", "gdb" }) {
		const String path = TestUtils::get_temp_path("gdscript_self_typed." + extension);
		{
			Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(file.is_valid());
			file->store_string(vformat("extends Resource\nconst Me = preload(\"gdscript_self_typed.%s\")\n@export var items: Array[Me]\n@export var others: Array[Me] = []\n@export var table: Dictionary[String, Me]\n", extension));
		}

		ObjectID id;
		{
			Ref<GDScript> script = ResourceLoader::load(path, "Script", ResourceFormatLoader::CACHE_MODE_IGNORE);
			REQUIRE(script.is_valid());
			REQUIRE(script->is_script_valid());
			id = script->get_instance_id();
#ifdef TOOLS_ENABLED
			script->update_exports();
			Variant default_value;
			REQUIRE(script->get_property_default_value("items", default_value));
			REQUIRE(Array(default_value).get_typed_script() == Variant(script));
#endif
			// What the language does with every script that is left at exit.
			script->clear();
			GDScriptCache::remove_script(path);
		}
		CHECK_MESSAGE(ObjectDB::get_instance(id) == nullptr, "A .", extension, " script holds itself.");
	}
}

TEST_CASE("[Modules][GDScript] Validate built-in API") {
	GDScriptLanguage *lang = GDScriptLanguage::get_singleton();

	// Validate methods.
	List<MethodInfo> builtin_methods;
	lang->get_public_functions(&builtin_methods);

	SUBCASE("[Modules][GDScript] Validate built-in methods") {
		for (const MethodInfo &mi : builtin_methods) {
			for (int64_t i = 0; i < mi.arguments.size(); ++i) {
				TEST_COND((mi.arguments[i].name.is_empty() || mi.arguments[i].name.begins_with("_unnamed_arg")),
						vformat("Unnamed argument in position %d of built-in method '%s'.", i, mi.name));
			}
		}
	}

	// Validate annotations.
	List<MethodInfo> builtin_annotations;
	lang->get_public_annotations(&builtin_annotations);

	SUBCASE("[Modules][GDScript] Validate built-in annotations") {
		for (const MethodInfo &ai : builtin_annotations) {
			for (int64_t i = 0; i < ai.arguments.size(); ++i) {
				TEST_COND((ai.arguments[i].name.is_empty() || ai.arguments[i].name.begins_with("_unnamed_arg")),
						vformat("Unnamed argument in position %d of built-in annotation '%s'.", i, ai.name));
			}
		}
	}
}

static void check_single_multiline_string_error(const String &p_string, int p_start_line, int p_start_column, int p_end_line, int p_end_column, const String &p_message) {
	const String source = String("var s = \"\"\"\n") + p_string + "\n\"\"\"\n";

	GDScriptParser parser;
	parser.parse(source, "", false);
	const List<GDScriptParser::ParserError> &errors = parser.get_errors();

	REQUIRE_MESSAGE(errors.size() == 1, vformat("Expected exactly one error, got %d.", errors.size()));

	const GDScriptParser::ParserError &error = errors.front()->get();

	CHECK(error.start_line == p_start_line);
	CHECK(error.start_column == p_start_column);
	CHECK(error.end_line == p_end_line);
	CHECK(error.end_column == p_end_column);
	CHECK(error.message == p_message);
}

// These can't be part of the regular parser tests because they cannot test the position information of errors.
TEST_CASE("[Modules][GDScript] Validate multi-line string error positions") {
	check_single_multiline_string_error(String::chr(0x200E), 2, 1, 2, 2, "Invisible text direction control character present in the string, escape it (\"\\u200e\") to avoid confusion.");
	check_single_multiline_string_error("\\Uzzzzzz", 2, 3, 2, 4, "Invalid hexadecimal digit in unicode escape sequence.");
	check_single_multiline_string_error("\\p", 2, 1, 2, 3, "Invalid escape in string.");
	check_single_multiline_string_error("abc\ndef\nghi\\p", 4, 4, 4, 6, "Invalid escape in string.");
	check_single_multiline_string_error("\\uD800\\uD800", 2, 11, 2, 13, "Invalid UTF-16 sequence in string, unpaired lead surrogate.");
	check_single_multiline_string_error("\\uDC00", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired trail surrogate.");
	check_single_multiline_string_error("\\uD800\\u0041", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired lead surrogate.");
	check_single_multiline_string_error("\\uD800\"abc", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired lead surrogate");
	check_single_multiline_string_error("\\uD800x", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired lead surrogate");
	check_single_multiline_string_error("\\uD800\\\n\\u0041", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired lead surrogate.");
	check_single_multiline_string_error("\\uD800\\", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired lead surrogate");
	check_single_multiline_string_error("\\uD800\\\nx", 2, 5, 2, 7, "Invalid UTF-16 sequence in string, unpaired lead surrogate");
}

} // namespace GDScriptTests
