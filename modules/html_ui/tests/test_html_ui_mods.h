/**************************************************************************/
/*  test_html_ui_mods.h                                                   */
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
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/view/html_component.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_mods.h"
#include "modules/html_ui/view/html_view.h"

// Mods (view/html_mods.cpp; task 798): a folder with a mod.json, the developer's script policy, and what a view of a mod gets.

namespace TestHtmlUIMods {

struct ScriptingOn {
	bool was_enabled = ScriptServer::is_scripting_enabled();
	ScriptingOn() {
		GDScriptLanguage::get_singleton()->init();
		ScriptServer::set_scripting_enabled(true);
		HtmlMods::clear_policies();
	}
	~ScriptingOn() {
		HtmlMods::clear_policies();
		ScriptServer::set_scripting_enabled(was_enabled);
		GDScriptLanguage::get_singleton()->finish();
	}
};

static const String TEST_DIR = "user://html_ui_mods_test";

static void write_file(const String &p_path, const String &p_text) {
	DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(p_path.get_base_dir()));
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

// A mod with a page, a component and a style sheet. Every script marks the environment, so a test can tell what ran and when:
// `<prefix>_STATIC` (a static initialiser, which runs when a script compiles), `<prefix>_INIT` (an instance was made), and
// `act()` and `hello()` answer with what only a script with engine access can know.
static String make_mod(const String &p_id, const String &p_scripts, const String &p_prefix) {
	const String dir = TEST_DIR.path_join(p_id);
	write_file(dir.path_join("mod.json"),
			"{ \"id\": \"" + p_id + "\", \"name\": \"Test mod\", \"version\": \"1.2.0\", \"api\": 1, \"scripts\": \"" + p_scripts + "\",\n"
																																	"  \"pages\": { \"main\": { \"html\": \"pages/main.html\", \"script\": \"pages/main.gd\" } },\n"
																																	"  \"sheets\": [\"theme.css\"],\n"
																																	"  \"components\": { \"card\": { \"html\": \"components/card.html\", \"script\": \"components/card.gd\" } } }\n");
	write_file(dir.path_join("theme.css"), "#hello { color: red; }\n");
	write_file(dir.path_join("pages/main.html"),
			"<!DOCTYPE html><html><body><p id='hello'>{{ hello() }}</p><p id='os'>{{ OS.get_name() }}</p><" + p_id + "-card id='c'></" + p_id + "-card></body></html>");
	write_file(dir.path_join("pages/main.gd"),
			"extends RefCounted\nfunc _init():\n\tOS.set_environment('" + p_prefix + "_PAGE', '1')\nfunc hello():\n\treturn 'hi'\n");
	write_file(dir.path_join("components/card.html"), "<div id='inner'>card</div>");
	write_file(dir.path_join("components/card.gd"),
			"extends HtmlComponent\nstatic var _s = _mark()\nstatic func _mark():\n\tOS.set_environment('" + p_prefix + "_STATIC', '1')\n\treturn 1\n"
																														"func _init():\n\tOS.set_environment('" +
					p_prefix + "_INIT', '1')\nfunc act():\n\treturn 'ran ' + OS.get_name()\n");
	return dir;
}

static void clear_env(const String &p_prefix) {
	for (const char *suffix : { "_STATIC", "_INIT", "_PAGE" }) {
		OS::get_singleton()->unset_environment(p_prefix + suffix);
	}
}

static HtmlView *make_view() {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->set_content_minimum_size(false);
	return view;
}

static bool has_message(const Ref<HtmlMod> &p_mod, const String &p_part) {
	for (const String &m : p_mod->get_messages()) {
		if (m.contains(p_part)) {
			return true;
		}
	}
	return false;
}

TEST_CASE("[HtmlUI][Mods] the manifest is read, and nothing is registered or run by reading it (task 798)") {
	ScriptingOn scripting;
	clear_env("HTMLUI_MODS_A");
	const String dir = make_mod("mods-a", "full", "HTMLUI_MODS_A");
	Ref<HtmlMod> mod = HtmlMod::read(dir);
	REQUIRE(mod.is_valid());
	CHECK(mod->is_valid());
	CHECK(mod->get_id() == "mods-a");
	CHECK(mod->get_name() == "Test mod");
	CHECK(mod->get_version() == "1.2.0");
	CHECK(mod->get_requested_policy() == HtmlMods::SCRIPTS_FULL);
	CHECK(mod->get_page_names() == PackedStringArray({ "main" }));
	CHECK(mod->get_component_names() == PackedStringArray({ "card" }));
	CHECK(mod->get_component_tag("card") == "mods-a-card");
	CHECK(has_message(mod, "not loaded")); // asks for full scripts, nobody allowed them: said when it is read
	CHECK(HtmlUI::ComponentRegistry::find("mods-a-card") == nullptr);
	CHECK(OS::get_singleton()->get_environment("HTMLUI_MODS_A_STATIC").is_empty());

	// scan() finds it by folder and reads manifests only.
	TypedArray<HtmlMod> found = HtmlMods::scan(TEST_DIR);
	bool listed = false;
	for (int i = 0; i < found.size(); i++) {
		Ref<HtmlMod> m = found[i];
		listed = listed || (m.is_valid() && m->get_id() == "mods-a");
	}
	CHECK(listed);
	CHECK(HtmlUI::ComponentRegistry::find("mods-a-card") == nullptr);

	// A folder with no mod.json is no mod.
	write_file(TEST_DIR.path_join("not-a-mod/readme.txt"), "x");
	CHECK(HtmlMod::read(TEST_DIR.path_join("not-a-mod")).is_null());
}

TEST_CASE("[HtmlUI][Mods] a bad manifest is reported, and paths leaving the folder are left out (task 798)") {
	ScriptingOn scripting;
	write_file(TEST_DIR.path_join("bad-json/mod.json"), "{ not json");
	Ref<HtmlMod> bad = HtmlMod::read(TEST_DIR.path_join("bad-json"));
	REQUIRE(bad.is_valid());
	CHECK_FALSE(bad->is_valid());
	CHECK(has_message(bad, "JSON"));

	write_file(TEST_DIR.path_join("bad-id/mod.json"), "{ \"id\": \"Bad Id\" }");
	Ref<HtmlMod> bad_id = HtmlMod::read(TEST_DIR.path_join("bad-id"));
	CHECK_FALSE(bad_id->is_valid());
	CHECK(has_message(bad_id, "\"id\""));

	write_file(TEST_DIR.path_join("future/mod.json"), "{ \"id\": \"future\", \"api\": 99 }");
	Ref<HtmlMod> future = HtmlMod::read(TEST_DIR.path_join("future"));
	CHECK_FALSE(future->is_valid());
	CHECK(has_message(future, "format"));

	write_file(TEST_DIR.path_join("escape/mod.json"),
			"{ \"id\": \"escape\", \"scripts\": \"full\", \"pages\": { \"a\": \"../outside.html\", \"b\": \"/etc/x.html\", \"c\": \"res://x.html\", \"d\": \"ok.html\", \"e\": \"x.exe\" },"
			" \"components\": { \"hack\": { \"html\": \"ok.html\", \"script\": \"../evil.gd\" } }, \"sheets\": [\"../a.css\", \"fine.css\"] }");
	Ref<HtmlMod> escape = HtmlMod::read(TEST_DIR.path_join("escape"));
	CHECK(escape->is_valid());
	CHECK(escape->get_page_names() == PackedStringArray({ "d" }));
	CHECK(escape->get_component_names() == PackedStringArray({ "hack" }));
	CHECK(has_message(escape, "../outside.html"));
	CHECK(has_message(escape, "/etc/x.html"));
	CHECK(has_message(escape, "res://x.html"));
	CHECK(has_message(escape, "x.exe"));
	CHECK(has_message(escape, "../evil.gd"));
	CHECK(has_message(escape, "../a.css"));
}

TEST_CASE("[HtmlUI][Mods] the developer's policy: the mod id, then the longest source folder, then the default (task 798)") {
	ScriptingOn scripting;
	CHECK(HtmlMods::get_default_script_policy() == HtmlMods::SCRIPTS_NONE); // nothing is allowed until the game says so
	CHECK(HtmlMods::get_script_policy("x", "user://mods/workshop/x") == HtmlMods::SCRIPTS_NONE);
	HtmlMods::set_source_policy("user://mods/workshop/", HtmlMods::SCRIPTS_SANDBOXED);
	HtmlMods::set_source_policy("user://mods/workshop/official", HtmlMods::SCRIPTS_FULL);
	CHECK(HtmlMods::get_script_policy("x", "user://mods/workshop/x") == HtmlMods::SCRIPTS_SANDBOXED);
	CHECK(HtmlMods::get_script_policy("x", "user://mods/workshop/official/x") == HtmlMods::SCRIPTS_FULL);
	CHECK(HtmlMods::get_script_policy("x", "user://mods/workshop-other/x") == HtmlMods::SCRIPTS_NONE); // a sibling is not inside
	HtmlMods::set_mod_policy("x", HtmlMods::SCRIPTS_NONE);
	CHECK(HtmlMods::get_script_policy("x", "user://mods/workshop/official/x") == HtmlMods::SCRIPTS_NONE); // the id wins
	HtmlMods::set_default_script_policy(HtmlMods::SCRIPTS_FULL);
	CHECK(HtmlMods::get_script_policy("y", "user://elsewhere/y") == HtmlMods::SCRIPTS_FULL);
	HtmlMods::clear_policies();
	CHECK(HtmlMods::get_script_policy("y", "user://elsewhere/y") == HtmlMods::SCRIPTS_NONE);
}

TEST_CASE("[HtmlUI][Mods] what the platform allows: SANDBOXED runs nothing yet, FULL is refused on the web unless allowed (task 798)") {
	String note;
	CHECK(HtmlMods::effective_policy(HtmlMods::SCRIPTS_NONE, false, false) == HtmlMods::SCRIPTS_NONE);
	CHECK(HtmlMods::effective_policy(HtmlMods::SCRIPTS_SANDBOXED, false, false, &note) == HtmlMods::SCRIPTS_NONE);
	CHECK(note.contains("not available yet"));
	CHECK(HtmlMods::effective_policy(HtmlMods::SCRIPTS_FULL, false, false) == HtmlMods::SCRIPTS_FULL);
	note = String();
	CHECK(HtmlMods::effective_policy(HtmlMods::SCRIPTS_FULL, true, false, &note) == HtmlMods::SCRIPTS_NONE);
	CHECK(note.contains("JavaScript"));
	CHECK(HtmlMods::effective_policy(HtmlMods::SCRIPTS_FULL, true, true) == HtmlMods::SCRIPTS_FULL);
}

TEST_CASE("[HtmlUI][Mods] FULL: a mod's component and page scripts run with engine access, in a sandboxed page (task 798)") {
	ScriptingOn scripting;
	clear_env("HTMLUI_MODS_FULL");
	const String dir = make_mod("mods-full", "full", "HTMLUI_MODS_FULL");
	HtmlMods::set_mod_policy("mods-full", HtmlMods::SCRIPTS_FULL);
	Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
	REQUIRE(mod.is_valid());
	CHECK(mod->get_policy() == HtmlMods::SCRIPTS_FULL);
	CHECK(mod->get_messages().is_empty());
	REQUIRE(HtmlUI::ComponentRegistry::find("mods-full-card") != nullptr);

	HtmlView *view = make_view();
	CHECK(mod->load_page(view, "main") == OK);
	view->update_now();
	// The page is a sandboxed view of the mod's folder, whatever the policy.
	CHECK(view->get_sandbox());
	CHECK(view->get_allowed_roots() == PackedStringArray({ dir + "/" }));
	// The page script is its model; the component's script ran with engine access.
	CHECK(view->get_element_by_id("hello")->get_text_content() == "hi");
	CHECK(!OS::get_singleton()->get_environment("HTMLUI_MODS_FULL_PAGE").is_empty());
	CHECK(!OS::get_singleton()->get_environment("HTMLUI_MODS_FULL_STATIC").is_empty());
	Ref<RefCounted> component = view->get_element_by_id("c")->get_component();
	REQUIRE(component.is_valid());
	CHECK(!OS::get_singleton()->get_environment("HTMLUI_MODS_FULL_INIT").is_empty());
	CHECK(String(component->call("act")) == "ran " + OS::get_singleton()->get_name());
	// The expressions of the page itself stay confined: a FULL script is not a FULL page.
	CHECK_FALSE(view->get_element_by_id("os")->get_text_content().contains(OS::get_singleton()->get_name()));
	// The mod's sheet and template reached the page.
	CHECK(view->get_element_by_id("inner").is_valid());
	memdelete(view);
	mod->unload();
	CHECK(HtmlUI::ComponentRegistry::find("mods-full-card") == nullptr);
	clear_env("HTMLUI_MODS_FULL");
}

TEST_CASE("[HtmlUI][Mods] NONE (the default): no script is loaded, not even compiled, the rest of the mod works (task 798)") {
	ScriptingOn scripting;
	clear_env("HTMLUI_MODS_NONE");
	const String dir = make_mod("mods-none", "full", "HTMLUI_MODS_NONE"); // the mod asks for full scripts; nobody gave them
	Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
	REQUIRE(mod.is_valid());
	CHECK(mod->get_requested_policy() == HtmlMods::SCRIPTS_FULL);
	CHECK(mod->get_policy() == HtmlMods::SCRIPTS_NONE);
	CHECK(has_message(mod, "not loaded"));
	const HtmlUI::ComponentDefinition *def = HtmlUI::ComponentRegistry::find("mods-none-card");
	REQUIRE(def != nullptr);
	CHECK(def->script_path.is_empty());
	CHECK(def->no_script); // the .gd beside card.html is not looked for either
	CHECK(HtmlUI::ComponentRegistry::load_script("mods-none-card").is_null());

	HtmlView *view = make_view();
	CHECK(mod->load_page(view, "main") == OK);
	view->update_now();
	CHECK(view->get_sandbox());
	CHECK(view->get_element_by_id("inner").is_valid()); // the template still expands
	CHECK(view->get_element_by_id("c")->get_component().is_null());
	CHECK(view->get_element_by_id("hello")->get_text_content() != "hi"); // no page script, no model
	for (const char *suffix : { "_STATIC", "_INIT", "_PAGE" }) {
		CHECK_MESSAGE(OS::get_singleton()->get_environment(String("HTMLUI_MODS_NONE") + suffix).is_empty(), suffix);
	}
	memdelete(view);
	mod->unload();
}

TEST_CASE("[HtmlUI][Mods] a mod asking above the policy, or declaring scripts it did not ask for, gets none (task 798)") {
	ScriptingOn scripting;
	clear_env("HTMLUI_MODS_ASK");
	clear_env("HTMLUI_MODS_QUIET");
	HtmlMods::set_default_script_policy(HtmlMods::SCRIPTS_FULL);
	// It says "none" but ships scripts: the manifest is wrong, so the scripts stay unloaded.
	const String quiet = make_mod("mods-quiet", "none", "HTMLUI_MODS_QUIET");
	Ref<HtmlMod> mod = HtmlMods::load_mod(quiet);
	CHECK(has_message(mod, "\"scripts\" is \"none\""));
	HtmlView *view = make_view();
	CHECK(mod->load_page(view, "main") == OK);
	view->update_now();
	CHECK(view->get_element_by_id("c")->get_component().is_null());
	CHECK(OS::get_singleton()->get_environment("HTMLUI_MODS_QUIET_PAGE").is_empty());
	memdelete(view);
	mod->unload();
	// The same mod asking for "full" runs under FULL (the control: the check above can fail).
	const String loud = make_mod("mods-loud", "full", "HTMLUI_MODS_ASK");
	Ref<HtmlMod> loud_mod = HtmlMods::load_mod(loud);
	CHECK(loud_mod->get_messages().is_empty());
	view = make_view();
	CHECK(loud_mod->load_page(view, "main") == OK);
	view->update_now();
	CHECK(view->get_element_by_id("c")->get_component().is_valid());
	memdelete(view);
	loud_mod->unload();
	// SANDBOXED has no confinement to run in yet: it runs nothing, and never falls back to FULL.
	HtmlMods::set_default_script_policy(HtmlMods::SCRIPTS_SANDBOXED);
	clear_env("HTMLUI_MODS_ASK");
	Ref<HtmlMod> sandboxed = HtmlMods::load_mod(loud);
	CHECK(sandboxed->get_configured_policy() == HtmlMods::SCRIPTS_SANDBOXED);
	CHECK(sandboxed->get_policy() == HtmlMods::SCRIPTS_NONE);
	CHECK(has_message(sandboxed, "not available yet"));
	view = make_view();
	CHECK(sandboxed->load_page(view, "main") == OK);
	view->update_now();
	CHECK(view->get_element_by_id("c")->get_component().is_null());
	CHECK(OS::get_singleton()->get_environment("HTMLUI_MODS_ASK_PAGE").is_empty());
	memdelete(view);
	sandboxed->unload();
	clear_env("HTMLUI_MODS_ASK");
}

TEST_CASE("[HtmlUI][Mods] a view of a mod expands its own mod's components and the game's, never another mod's (task 798)") {
	ScriptingOn scripting;
	Ref<HtmlMod> one = HtmlMods::load_mod(make_mod("mods-one", "none", "HTMLUI_MODS_ONE"));
	Ref<HtmlMod> two = HtmlMods::load_mod(make_mod("mods-two", "none", "HTMLUI_MODS_TWO"));
	HtmlView::register_component_source("game-badge", "<span id='badge'>game</span>");
	const String html = "<!DOCTYPE html><body><mods-one-card id='a'></mods-one-card><mods-two-card id='b'></mods-two-card><game-badge id='g'></game-badge></body>";
	HtmlView *view = make_view();
	view->set_sandbox(true);
	view->set_component_scope("mods-one");
	view->load_html_string(html);
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_child_count() == 1); // its own
	CHECK(view->get_element_by_id("b")->get_child_count() == 0); // another mod's
	CHECK(view->get_element_by_id("g")->get_child_count() == 1); // the game's
	memdelete(view);
	// A view of the game has no scope and sees what is registered.
	view = make_view();
	view->load_html_string(html);
	view->update_now();
	CHECK(view->get_element_by_id("a")->get_child_count() == 1);
	CHECK(view->get_element_by_id("b")->get_child_count() == 1);
	memdelete(view);
	HtmlView::unregister_component("game-badge");
	one->unload();
	two->unload();
}

TEST_CASE("[HtmlUI][Mods] a mod cannot take a tag the game or another mod already has (task 798)") {
	ScriptingOn scripting;
	HtmlView::register_component_source("mods-taken-card", "<b>game</b>");
	Ref<HtmlMod> mod = HtmlMods::load_mod(make_mod("mods-taken", "none", "HTMLUI_MODS_TAKEN"));
	CHECK(has_message(mod, "already taken"));
	const HtmlUI::ComponentDefinition *def = HtmlUI::ComponentRegistry::find("mods-taken-card");
	REQUIRE(def != nullptr);
	CHECK(def->owner_mod.is_empty());
	CHECK(def->from_source);
	mod->unload(); // does not remove what it never registered
	CHECK(HtmlUI::ComponentRegistry::find("mods-taken-card") != nullptr);
	HtmlView::unregister_component("mods-taken-card");
}

} // namespace TestHtmlUIMods
