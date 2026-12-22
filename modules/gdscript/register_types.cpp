/**************************************************************************/
/*  register_types.cpp                                                    */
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

#include "register_types.h"

#include "gdscript.h"
#include "gdscript_analyzer.h"
#include "gdscript_cache.h"
#include "gdscript_parser.h"
#include "gdscript_resource_format.h"
#include "gdscript_tokenizer_buffer.h"
#include "gdscript_utility_functions.h"

#ifdef TOOLS_ENABLED
#include "editor/gdscript_braced_conversion.h"
#include "editor/gdscript_editor_language.h"
#include "editor/gdscript_highlighter.h"
#include "editor/gdscript_translation_parser_plugin.h"
#include "editor/script/script_editor_plugin.h"

#ifndef GDSCRIPT_NO_LSP
#include "language_server/gdscript_language_protocol.h"
#include "language_server/gdscript_language_server.h"
#endif
#endif // TOOLS_ENABLED

#ifdef TESTS_ENABLED
#include "tests/test_gdscript.h"
#endif

#include "core/config/project_settings.h"
#include "core/core_globals.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "core/os/os.h"

#ifdef TOOLS_ENABLED
#include "editor/editor_node.h"
#include "editor/export/editor_export.h"
#include "editor/translations/editor_translation_parser.h"
#include "scene/resources/packed_scene.h"

#ifndef GDSCRIPT_NO_LSP
#include "core/config/engine.h"
#endif
#endif // TOOLS_ENABLED

#ifdef TESTS_ENABLED
#include "tests/test_macros.h"
#endif

GDScriptLanguage *script_language_gd = nullptr;
Ref<ResourceFormatLoaderGDScript> resource_loader_gd;
Ref<ResourceFormatSaverGDScript> resource_saver_gd;
GDScriptCache *gdscript_cache = nullptr;

#ifdef TOOLS_ENABLED

Ref<GDScriptEditorTranslationParserPlugin> gdscript_translation_parser_plugin;

class GDScriptExportPlugin : public EditorExportPlugin {
	GDSOFTCLASS(GDScriptExportPlugin, EditorExportPlugin);

	static constexpr EditorExportPreset::ScriptExportMode DEFAULT_SCRIPT_MODE = EditorExportPreset::MODE_SCRIPT_BINARY_TOKENS_COMPRESSED;
	EditorExportPreset::ScriptExportMode script_mode = DEFAULT_SCRIPT_MODE;

protected:
	virtual void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override {
		script_mode = DEFAULT_SCRIPT_MODE;

		const Ref<EditorExportPreset> &preset = get_export_preset();
		if (preset.is_valid()) {
			script_mode = preset->get_script_export_mode();
		}
	}

	// Parses and analyzes one script as the editor does. Returns whether it has no errors.
	bool _check_script(const String &p_path, const String &p_source, const HashSet<String> &p_paths, EditorExportPlatform::ExportMessageType p_error_type) {
		GDScriptParser parser;
		if (parser.parse(p_source, p_path, false) == OK) {
			GDScriptAnalyzer(&parser).analyze();
		}
		for (const GDScriptParser::ParserError &error : parser.get_errors()) {
			get_export_platform()->add_message(p_error_type, TTR("Scripts"), vformat("%s:%d: %s", p_path, error.start_line, error.message));
		}
		if (!parser.get_errors().is_empty()) {
			return false;
		}

		// Fine in the project, but not in the exported game if it needs something the preset leaves out. Only a warning: the
		// script may be one the game never loads, such as a test.
		HashSet<String> left_out;
		for (const String &preloaded : parser.get_preloaded_paths()) {
			const String path = ResourceUID::ensure_path(preloaded.get_slice("::", 0));
			if (path.begins_with("res://") && !p_paths.has(path)) {
				left_out.insert(path);
			}
		}
		for (const KeyValue<String, Ref<GDScriptParserRef>> &E : parser.get_depended_parsers()) {
			const String path = E.key.get_slice("::", 0);
			if (path.begins_with("res://") && !p_paths.has(path)) {
				left_out.insert(path);
			}
		}
		left_out.erase(p_path.get_slice("::", 0));
		for (const String &path : left_out) {
			get_export_platform()->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, TTR("Scripts"), vformat(TTR("%s: needs %s, which this preset does not export. The script will not load in the exported project."), p_path, path));
		}
		return true;
	}

	virtual bool _check_files(const HashSet<String> &p_paths) override {
		const Ref<EditorExportPreset> &preset = get_export_preset();
		const bool errors_fail = preset.is_null() || preset->get_script_errors_fail_export();
		const EditorExportPlatform::ExportMessageType error_type = errors_fail ? EditorExportPlatform::EXPORT_MESSAGE_ERROR : EditorExportPlatform::EXPORT_MESSAGE_WARNING;

		const uint64_t start = OS::get_singleton()->get_ticks_usec();
		int checked = 0;
		bool all_ok = true;
		for (const String &path : p_paths) {
			if (GDScriptLanguage::is_gdscript_path(path)) {
				checked++;
				all_ok = _check_script(path, FileAccess::get_file_as_string(path), p_paths, error_type) && all_ok;
			} else if (path.get_extension() == "tscn" && FileAccess::get_file_as_string(path).contains("[sub_resource type=\"GDScript\"")) {
				// Scripts built into the scene. Loading it prints the errors too, so it is quiet here.
				CoreGlobals::print_error_enabled = false;
				Ref<PackedScene> scene = ResourceLoader::load(path, "PackedScene", ResourceFormatLoader::CACHE_MODE_IGNORE);
				CoreGlobals::print_error_enabled = true;
				if (scene.is_null()) {
					continue;
				}
				for (const Ref<Resource> &resource : scene->get_state()->get_sub_resources()) {
					const Ref<GDScript> script = resource;
					if (script.is_valid()) {
						checked++;
						all_ok = _check_script(script->get_path(), script->get_source_code(), p_paths, error_type) && all_ok;
					}
				}
			}
		}
		print_verbose(vformat("GDScript: Checked %d scripts for the export in %d ms.", checked, (OS::get_singleton()->get_ticks_usec() - start) / 1000));
		return all_ok || !errors_fail;
	}

	virtual void _export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) override {
		if (!GDScriptLanguage::is_gdscript_path(p_path) || script_mode == EditorExportPreset::MODE_SCRIPT_TEXT) { // GDB
			return;
		}

		Vector<uint8_t> file = FileAccess::get_file_as_bytes(p_path);
		if (file.is_empty()) {
			return;
		}

		String source = String::utf8(reinterpret_cast<const char *>(file.ptr()), file.size());
		GDScriptTokenizerBuffer::CompressMode compress_mode = script_mode == EditorExportPreset::MODE_SCRIPT_BINARY_TOKENS_COMPRESSED ? GDScriptTokenizerBuffer::COMPRESS_ZSTD : GDScriptTokenizerBuffer::COMPRESS_NONE;
		// GDB: A `.gdb` file compiles to `.gdbc`, so `foo.gd` and `foo.gdb` in one folder do not collide (plan D9).
		const bool braced = GDScriptTokenizer::is_braced_path(p_path);
		file = GDScriptTokenizerBuffer::parse_code_string(source, compress_mode, braced);
		if (file.is_empty()) {
			return;
		}

		add_file(p_path.get_basename() + (braced ? ".gdbc" : ".gdc"), file, true);
	}

public:
	virtual String get_name() const override { return "GDScript"; }
};

static void _editor_init() {
	Ref<GDScriptExportPlugin> gd_export;
	gd_export.instantiate();
	EditorExport::get_singleton()->add_export_plugin(gd_export);

#ifdef TOOLS_ENABLED
	Ref<GDScriptSyntaxHighlighter> gdscript_syntax_highlighter;
	gdscript_syntax_highlighter.instantiate();
	ScriptEditor::get_singleton()->register_syntax_highlighter(gdscript_syntax_highlighter);
#endif
}

#endif // TOOLS_ENABLED

void initialize_gdscript_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SERVERS) {
		GDREGISTER_CLASS(GDScript);
		GDREGISTER_INTERNAL_CLASS(GDScriptFunctionState);

		script_language_gd = memnew(GDScriptLanguage);
		ScriptServer::register_language(script_language_gd);

		resource_loader_gd.instantiate();
		ResourceLoader::add_resource_format_loader(resource_loader_gd);

		resource_saver_gd.instantiate();
		ResourceSaver::add_resource_format_saver(resource_saver_gd);

		gdscript_cache = memnew(GDScriptCache);

		GDScriptUtilityFunctions::register_functions();
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_SERVERS) {
		EditorNode::add_init_callback(_editor_init);

		gdscript_translation_parser_plugin.instantiate();
		EditorTranslationParser::get_singleton()->add_parser(gdscript_translation_parser_plugin, EditorTranslationParser::STANDARD);
	} else if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		memnew(GDScriptEditorLanguage);
#ifdef GDSCRIPT_BRACES_ENABLED
		// GDB: Braced GDScript in the editor.
		GLOBAL_DEF(PropertyInfo(Variant::BOOL, "editor/script/braced_gdscript_by_default"), false);
		EditorPlugins::add_by_type<GDScriptBracedEditorPlugin>();
#endif // GDSCRIPT_BRACES_ENABLED

		GDREGISTER_CLASS(GDScriptSyntaxHighlighter);
#ifndef GDSCRIPT_NO_LSP
		register_lsp_types();
		memnew(GDScriptLanguageProtocol);
		EditorPlugins::add_by_type<GDScriptLanguageServer>();

		Engine::Singleton singleton("GDScriptLanguageProtocol", GDScriptLanguageProtocol::get_singleton());
		singleton.editor_only = true;
		Engine::get_singleton()->add_singleton(singleton);
#endif // !GDSCRIPT_NO_LSP
	}
#endif // TOOLS_ENABLED
}

void uninitialize_gdscript_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SERVERS) {
		ScriptServer::unregister_language(script_language_gd);

		memdelete(gdscript_cache);
		memdelete(script_language_gd);

		ResourceLoader::remove_resource_format_loader(resource_loader_gd);
		resource_loader_gd.unref();

		ResourceSaver::remove_resource_format_saver(resource_saver_gd);
		resource_saver_gd.unref();

		GDScriptParser::cleanup();
		GDScriptUtilityFunctions::unregister_functions();
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		EditorTranslationParser::get_singleton()->remove_parser(gdscript_translation_parser_plugin, EditorTranslationParser::STANDARD);
		gdscript_translation_parser_plugin.unref();
#ifndef GDSCRIPT_NO_LSP
		memdelete(GDScriptLanguageProtocol::get_singleton());
#endif // GDSCRIPT_NO_LSP
		memdelete(GDScriptEditorLanguage::get_singleton());
	}
#endif // TOOLS_ENABLED
}

#ifdef TESTS_ENABLED
int test_tokenizer() {
	GDScriptTests::test(GDScriptTests::TestType::TEST_TOKENIZER);
	return 0;
}

int test_tokenizer_buffer() {
	GDScriptTests::test(GDScriptTests::TestType::TEST_TOKENIZER_BUFFER);
	return 0;
}

int test_parser() {
	GDScriptTests::test(GDScriptTests::TestType::TEST_PARSER);
	return 0;
}

int test_compiler() {
	GDScriptTests::test(GDScriptTests::TestType::TEST_COMPILER);
	return 0;
}

int test_bytecode() {
	GDScriptTests::test(GDScriptTests::TestType::TEST_BYTECODE);
	return 0;
}

REGISTER_TEST_COMMAND("gdscript-tokenizer", &test_tokenizer);
REGISTER_TEST_COMMAND("gdscript-tokenizer-buffer", &test_tokenizer_buffer);
REGISTER_TEST_COMMAND("gdscript-parser", &test_parser);
REGISTER_TEST_COMMAND("gdscript-compiler", &test_compiler);
REGISTER_TEST_COMMAND("gdscript-bytecode", &test_bytecode);
REGISTER_TEST_COMMAND("gdscript-generate-tests", &GDScriptTests::generate_tests);
#endif
