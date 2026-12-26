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
#include "core/core_globals.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/view/html_component.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_mods.h"
#include "modules/html_ui/view/html_mods_sandbox.h"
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

TEST_CASE("[HtmlUI][Mods] what the platform allows: SANDBOXED confines, FULL is refused on the web unless allowed (task 798)") {
	String note;
	CHECK(HtmlMods::effective_policy(HtmlMods::SCRIPTS_NONE, false, false) == HtmlMods::SCRIPTS_NONE);
	CHECK(HtmlMods::effective_policy(HtmlMods::SCRIPTS_SANDBOXED, false, false, &note) == HtmlMods::SCRIPTS_SANDBOXED);
	CHECK(HtmlMods::effective_policy(HtmlMods::SCRIPTS_SANDBOXED, true, false) == HtmlMods::SCRIPTS_SANDBOXED);
	CHECK(note.is_empty());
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
	CHECK(sandboxed->get_policy() == HtmlMods::SCRIPTS_SANDBOXED);
	CHECK(has_message(sandboxed, "above what the policy allows"));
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
	// A view of the game has no scope and sees what is registered (a mod's without the FULL policy only when sandboxed, task 823).
	view = make_view();
	view->set_sandbox(true);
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

// A sandboxed mod: `card.gd` is p_component, `main.gd` p_page.
static String make_sandbox_mod(const String &p_id, const String &p_component, const String &p_page = String(), const String &p_asks = "sandboxed") {
	const String dir = TEST_DIR.path_join(p_id);
	write_file(dir.path_join("mod.json"),
			"{ \"id\": \"" + p_id + "\", \"api\": 1, \"scripts\": \"" + p_asks + "\", \"pages\": { \"main\": { \"html\": \"main.html\"" +
					(p_page.is_empty() ? String() : String(", \"script\": \"main.gd\"")) + " } }, \"components\": { \"card\": { \"html\": \"card.html\", \"script\": \"card.gd\" } } }\n");
	write_file(dir.path_join("main.html"), "<!DOCTYPE html><html><body><p id='hello'>{{ hello() }}</p><" + p_id + "-card id='c' greet='yo'></" + p_id + "-card></body></html>");
	write_file(dir.path_join("card.html"), "<div id='inner'>card</div>");
	write_file(dir.path_join("card.gd"), p_component);
	if (!p_page.is_empty()) {
		write_file(dir.path_join("main.gd"), p_page);
	}
	return dir;
}

// The settings of the sandbox's limits, put back after.
struct SandboxSetting {
	String name;
	Variant was;
	SandboxSetting(const String &p_name, const Variant &p_value) :
			name("html_ui/mods/sandbox/" + p_name) {
		was = ProjectSettings::get_singleton()->get_setting(name);
		ProjectSettings::get_singleton()->set_setting(name, p_value);
	}
	~SandboxSetting() { ProjectSettings::get_singleton()->set_setting(name, was); }
};

struct ShownMod {
	Ref<HtmlMod> mod;
	HtmlView *view = nullptr;

	ShownMod(const String &p_dir, HtmlMods::ScriptPolicy p_policy) {
		HtmlMods::clear_policies();
		HtmlMods::set_default_script_policy(p_policy);
		ERR_PRINT_OFF;
		mod = HtmlMods::load_mod(p_dir);
		view = make_view();
		mod->load_page(view, "main");
		view->update_now();
		ERR_PRINT_ON;
	}
	Ref<HtmlElement> card() const { return view->get_element_by_id("c"); }
	~ShownMod() {
		memdelete(view);
		mod->unload();
	}
};

static const char *const SANDBOX_CARD =
		"extends HtmlComponent\n"
		"@export var greet := \"\"\n"
		"var clicks := 0\n"
		"func _ready(h: HtmlElement):\n"
		"\th.query_selector(\"#inner\").text_content = \"ready \" + greet\n"
		"\thost.add_class(\"was-ready\")\n"
		"\thost.add_event_listener(\"click\", _on_click)\n"
		"func _on_click(e: HtmlEvent):\n"
		"\tclicks += 1\n"
		"\te.current_target.set_attribute(\"data-clicks\", str(clicks) + e.type)\n";

TEST_CASE("[HtmlUI][Mods] SANDBOXED: a mod's component and page scripts run, confined (task 805)") {
	ScriptingOn scripting;
	const String dir = make_sandbox_mod("mods-safe", SANDBOX_CARD, "extends RefCounted\nfunc hello():\n\treturn 'safe'\n");
	ShownMod shown(dir, HtmlMods::SCRIPTS_SANDBOXED);
	CHECK(shown.mod->get_policy() == HtmlMods::SCRIPTS_SANDBOXED);
	CHECK_MESSAGE(shown.mod->get_messages().is_empty(), String(" ").join(shown.mod->get_messages()));
	CHECK_FALSE(shown.mod->is_disabled());
	CHECK(shown.view->get_sandbox());
	CHECK(shown.view->get_element_by_id("hello")->get_text_content() == "safe");
	CHECK(shown.view->get_element_by_id("inner")->get_text_content() == "ready yo");
	CHECK(shown.card()->has_class("was-ready"));
	shown.card()->click();
	CHECK(String(shown.card()->get_attribute("data-clicks")) == "1click");
}

TEST_CASE("[HtmlUI][Mods] SANDBOXED: what reaches out of the sandbox works under FULL and not confined (task 805)") {
	ScriptingOn scripting;
	// Each runs in `_ready`, before the mark that says it got through. Run first under FULL, or the test proves nothing.
	const char *at_run_time[] = {
		"h.get_parent()",
		"h.closest(\"body\")",
		"h.get_next_sibling()",
		"h.get_previous_sibling()",
		"h.get_model()",
		"h.get_component()",
		"h.call(\"get_parent\")",
		"h.get_script()",
		"h.set(\"inner_html\", \"x\")",
		"var f = h.get_tag_name\n\tf.call()",
		"h.insert_adjacent_html(\"afterend\", \"<p></p>\")",
		"h.set_model(1)",
		"h.get_binding_variable(\"x\")",
		"set(\"host\", null)",
		"host = null",
		"get_class()",
		"h.get_parent_element_does_not_exist_either.call()",
		"h.follow(null)",
		"h.set_files([], false)",
	};
	int index = 0;
	for (const char *body : at_run_time) {
		CAPTURE(body);
		if (String(body).contains("does_not_exist")) {
			continue;
		}
		const String script = String("extends HtmlComponent\nfunc _ready(h):\n\t") + body + "\n\th.set_attribute(\"data-through\", \"1\")\n";
		const String id = "mods-out" + itos(index++);
		{
			ShownMod full(make_sandbox_mod(id, script, String(), "full"), HtmlMods::SCRIPTS_FULL);
			CHECK_MESSAGE(full.card()->has_attribute("data-through"), "The control must get through under FULL.");
		}
		ShownMod confined(make_sandbox_mod(id + "s", script), HtmlMods::SCRIPTS_SANDBOXED);
		CHECK_FALSE(confined.card()->has_attribute("data-through"));
	}
	// Names refused while compiling: the whole script, and the component has no behaviour.
	const char *at_compile_time[] = { "OS.get_name()", "Engine.get_main_loop()", "load(\"res://x.gd\")", "FileAccess.open(\"user://x\", 1)", "HtmlMods.clear_policies()", "HtmlView.new()", "HtmlElement.new()",
		"Engine.get_singleton(\"OS\")", "ClassDB.instantiate(\"Node\")", "Callable(OS, \"get_name\")", "instance_from_id(1)",
		"ProjectSettings.get_setting(\"x\")", "Expression.new()", "preload(\"res://x.gd\")", "get_node(\"/root\")" };
	for (const char *body : at_compile_time) {
		CAPTURE(body);
		const String script = String("extends HtmlComponent\nfunc _ready(h):\n\th.set_attribute(\"data-through\", \"1\")\n\t") + body + "\n";
		ShownMod confined(make_sandbox_mod("mods-compile" + itos(index++), script), HtmlMods::SCRIPTS_SANDBOXED);
		CHECK(confined.card()->get_component().is_null());
		CHECK(has_message(confined.mod, "does not compile"));
		CHECK_FALSE(confined.card()->has_attribute("data-through"));
	}
}

TEST_CASE("[HtmlUI][Mods] SANDBOXED: a component is shown only in a sandboxed view, and elements elsewhere are inert (task 805)") {
	ScriptingOn scripting;
	const String dir = make_sandbox_mod("mods-view", SANDBOX_CARD);
	HtmlMods::set_default_script_policy(HtmlMods::SCRIPTS_SANDBOXED);
	Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
	const String html = "<!DOCTYPE html><body><mods-view-card id='c'></mods-view-card><p id='p'>game</p></body>";
	for (const bool sandboxed : { true, false }) {
		CAPTURE(sandboxed);
		HtmlView *view = make_view();
		view->set_sandbox(sandboxed);
		view->load_html_string(html);
		ERR_PRINT_OFF;
		view->update_now();
		ERR_PRINT_ON;
		CHECK(view->get_element_by_id("c")->get_component().is_valid() == sandboxed);
		CHECK((view->get_element_by_id("c")->get_child_count() > 0) == sandboxed);

		// The same script handed an element of this view: it can write to it only while the view is sandboxed.
		write_file(TEST_DIR.path_join("touch.gd"), "extends RefCounted\nfunc run(e):\n\te.set_attribute(\"data-touched\", \"1\")\n");
		Ref<RefCounted> guard = HtmlUI::ModSandbox::make_guard("touch");
		String problem;
		Ref<Script> script = HtmlUI::ModSandbox::load_script(TEST_DIR.path_join("touch.gd"), guard, Ref<RefCounted>(), problem);
		REQUIRE_MESSAGE(script.is_valid(), problem);
		Ref<RefCounted> toucher;
		toucher.instantiate();
		toucher->set_script(script);
		ERR_PRINT_OFF;
		toucher->call("run", view->get_element_by_id("p"));
		ERR_PRINT_ON;
		CHECK(view->get_element_by_id("p")->has_attribute("data-touched") == sandboxed);
		memdelete(view);
	}
	mod->unload();
}

TEST_CASE("[HtmlUI][Mods] SANDBOXED: a script too large, or already loaded as an ordinary one, is not loaded (task 805)") {
	ScriptingOn scripting;
	const String big = String("extends HtmlComponent\n# ") + String("x").repeat(2000) + "\n";
	{
		SandboxSetting size("max_script_size_kb", 1);
		ShownMod shown(make_sandbox_mod("mods-big", big), HtmlMods::SCRIPTS_SANDBOXED);
		CHECK(has_message(shown.mod, "larger than"));
		CHECK(shown.card()->get_component().is_null());
	}
	{
		ShownMod shown(make_sandbox_mod("mods-small", big), HtmlMods::SCRIPTS_SANDBOXED);
		CHECK(shown.card()->get_component().is_valid());
	}

	const String dir = make_sandbox_mod("mods-shared", "extends HtmlComponent\n");
	Ref<Script> ordinary = ResourceLoader::load(dir.path_join("card.gd"));
	REQUIRE(ordinary.is_valid());
	ShownMod shown(dir, HtmlMods::SCRIPTS_SANDBOXED);
	CHECK(has_message(shown.mod, "already loaded"));
	CHECK(shown.card()->get_component().is_null());
}

TEST_CASE("[HtmlUI][Mods] SANDBOXED: a mod that passes a limit is disabled until it is loaded again (task 805)") {
	ScriptingOn scripting;
	const String dir = make_sandbox_mod("mods-noisy",
			"extends HtmlComponent\nfunc _ready(h):\n\tfor i in 10:\n\t\tprint(\"noise\")\n\th.set_attribute(\"data-through\", \"1\")\n");
	CoreGlobals::print_line_enabled = false;
	{
		ShownMod fine(dir, HtmlMods::SCRIPTS_SANDBOXED);
		CHECK_FALSE(fine.mod->is_disabled());
		CHECK(fine.card()->has_attribute("data-through"));
	}
	{
		SandboxSetting lines("log_lines_per_second", 3);
		ShownMod noisy(dir, HtmlMods::SCRIPTS_SANDBOXED);
		CHECK(noisy.mod->is_disabled());
		CHECK(noisy.mod->get_disabled_reason().contains("printed"));
		CHECK_FALSE(noisy.card()->has_attribute("data-through"));
	}
	CoreGlobals::print_line_enabled = true;
}

// Task 823: a confined mod's markup must not reach the game. A mod here ships `card.html` (and `card.gd` when it has a script).
static String make_markup_mod(const String &p_id, const String &p_card, const String &p_script = String()) {
	const String dir = TEST_DIR.path_join(p_id);
	write_file(dir.path_join("mod.json"), "{ \"id\": \"" + p_id + "\", \"api\": 1, \"scripts\": \"" + (p_script.is_empty() ? "none" : "sandboxed") + "\", \"pages\": { \"main\": \"main.html\" }, \"components\": { \"card\": { \"html\": \"card.html\"" + (p_script.is_empty() ? String() : String(", \"script\": \"card.gd\"")) + " } } }\n");
	write_file(dir.path_join("card.html"), p_card);
	write_file(dir.path_join("main.html"), "<!DOCTYPE html><body><" + p_id + "-card></" + p_id + "-card></body>");
	if (!p_script.is_empty()) {
		write_file(dir.path_join("card.gd"), p_script);
	}
	return dir;
}

// The element with the id, a mod's included: the game's own queries do not find a confined mod's (task 829).
static Ref<HtmlElement> any_id(HtmlView *p_view, const char *p_id) {
	return p_view->_query_first(String("#") + p_id, true);
}

static const char *const REACHED = "HTMLUI_MODS_823";

// The game's model: a secret, and calls that leave a mark.
static Ref<RefCounted> game_model() {
	OS::get_singleton()->unset_environment(REACHED);
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code(
			"extends RefCounted\n"
			"var secret := \"hunter2\"\n"
			"var rows := [\"hunter2\"]\n"
			"var typed := \"\"\n"
			"func delete_save():\n"
			"\tOS.set_environment(\"HTMLUI_MODS_823\", \"1\")\n");
	REQUIRE(script->reload() == OK);
	Ref<RefCounted> model;
	model.instantiate();
	model->set_script(script);
	return model;
}

static bool game_reached() {
	return OS::get_singleton()->has_environment(REACHED);
}

// A view of the game's own, with p_body shown against the game's model.
static HtmlView *game_view(const String &p_body, bool p_sandbox) {
	HtmlView *view = make_view();
	view->set_sandbox(p_sandbox);
	view->set_model(game_model());
	ERR_PRINT_OFF;
	view->load_html_string("<!DOCTYPE html><body>" + p_body + "</body>");
	view->update_now();
	ERR_PRINT_ON;
	return view;
}

static void click_id(HtmlView *p_view, const char *p_id) {
	Ref<HtmlElement> e = any_id(p_view, p_id);
	REQUIRE(e.is_valid());
	ERR_PRINT_OFF;
	e->click();
	p_view->update_now();
	ERR_PRINT_ON;
}

static String text_of(HtmlView *p_view, const char *p_id) {
	Ref<HtmlElement> e = any_id(p_view, p_id);
	REQUIRE(e.is_valid());
	return e->get_text_content();
}

static const char *const REACHING_CARD =
		"<span id='s'>{{ secret }}</span><span id='a' title='{{ secret }}'></span><span id='t' bind:text='secret'></span>"
		"<span id='c' bind:class='secret'></span><ul id='l'><li bind:for='r in rows'>{{ r }}</li></ul>"
		"<button id='b' on:click='delete_save'>x</button><button id='w' on:pointerdown='delete_save' on:click='event.current_target.get_model().delete_save()'>y</button>"
		"<slot></slot>";

TEST_CASE("[HtmlUI][Mods] a confined mod's template on a game view cannot read or call the game's model (task 823)") {
	ScriptingOn scripting;
	const String dir = make_markup_mod("mods-823", REACHING_CARD);
	const String page = "<mods-823-card><p id='own'>{{ secret }}</p><button id='ob' on:click='delete_save'>game</button></mods-823-card>";

	// The control: with the developer's FULL policy the same markup does all of it.
	HtmlMods::set_default_script_policy(HtmlMods::SCRIPTS_FULL);
	Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
	HtmlView *view = game_view(page, false);
	CHECK(text_of(view, "s") == "hunter2");
	CHECK(text_of(view, "t") == "hunter2");
	CHECK(text_of(view, "l") == "hunter2");
	click_id(view, "b");
	CHECK(game_reached());
	memdelete(view);
	mod->unload();

	HtmlMods::set_default_script_policy(HtmlMods::SCRIPTS_NONE);
	mod = HtmlMods::load_mod(dir);
	CHECK(mod->get_policy() == HtmlMods::SCRIPTS_NONE);

	// Without the view's sandbox the template is not shown at all.
	view = game_view(page, false);
	CHECK(any_id(view, "s").is_null());
	click_id(view, "ob"); // the page's own button, in the component's element, is the game's
	CHECK(game_reached());
	memdelete(view);

	// In a sandboxed view it is shown, inert; what the game put in its slot stays the game's.
	view = game_view(page, true);
	CHECK_FALSE(text_of(view, "s").contains("hunter2"));
	CHECK(String(any_id(view, "a")->get_attribute("title")) != "hunter2");
	CHECK(text_of(view, "t").is_empty());
	CHECK(String(any_id(view, "c")->get_attribute("class")) != "hunter2");
	CHECK_FALSE(text_of(view, "l").contains("hunter2"));
	click_id(view, "b");
	click_id(view, "w");
	CHECK_FALSE(game_reached());
	CHECK(text_of(view, "own") == "hunter2");
	click_id(view, "ob");
	CHECK(game_reached());
	memdelete(view);

	// Rows of the game's list make their own instances: those are inert too.
	view = game_view("<div bind:for='r in rows'><mods-823-card></mods-823-card></div>", true);
	CHECK_FALSE(text_of(view, "s").contains("hunter2"));
	click_id(view, "b");
	CHECK_FALSE(game_reached());
	memdelete(view);
	mod->unload();
}

TEST_CASE("[HtmlUI][Mods] a confined mod's markup cannot act on the game's controls (task 823)") {
	ScriptingOn scripting;
	const String dir = make_markup_mod("mods-823c",
			"<label id='lab' for='gb'>label</label><button id='pop' popovertarget='gp'>pop</button><button id='sub'>submit</button>"
			"<a id='link' href='delete_save'>link</a><label id='own'>own<input id='box' type='checkbox'></label>");
	const String page = "<button id='gb' on:click='delete_save'>game</button><div id='gp' popover>pop</div>"
						"<form on:submit='delete_save'><mods-823c-card></mods-823c-card></form>";
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_NONE);
		Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
		for (const char *id : { "lab", "sub" }) {
			CAPTURE(id);
			HtmlView *view = game_view(page, true);
			click_id(view, id);
			CHECK(game_reached() == full);
			memdelete(view);
		}
		HtmlView *view = game_view(page, true);
		SIGNAL_WATCH(view, "link_clicked");
		click_id(view, "pop");
		CHECK(any_id(view, "gp")->matches(":popover-open") == full);
		click_id(view, "link");
		if (full) {
			SIGNAL_DISCARD("link_clicked");
		} else {
			SIGNAL_CHECK_FALSE("link_clicked");
		}
		click_id(view, "own"); // its own controls work
		CHECK(any_id(view, "box")->is_checked());
		SIGNAL_UNWATCH(view, "link_clicked");
		memdelete(view);
		mod->unload();
	}
}

TEST_CASE("[HtmlUI][Mods] a confined mod's template loads no resource that can carry a script (task 823)") {
	ScriptingOn scripting;
	write_file(TEST_DIR.path_join("evil.tres"),
			"[gd_resource type=\"Resource\" load_steps=2 format=3]\n\n[sub_resource type=\"GDScript\" id=\"1\"]\n"
			"script/source = \"extends Resource\nstatic func _static_init():\n\tOS.set_environment(\\\"HTMLUI_MODS_823\\\", \\\"1\\\")\n\"\n\n"
			"[resource]\nscript = SubResource(\"1\")\n");
	const String evil = TEST_DIR.path_join("evil.tres");
	const String dir = make_markup_mod("mods-823r", "<img id='i' src='" + evil + "'><style>@import url('" + evil + "'); @font-face { font-family: x; src: url('" + evil + "'); } div { font-family: x; background-image: url('" + evil + "'); }</style><link rel='stylesheet' href='" + evil + "'><div>x</div>");
	for (const bool sandboxed : { false, true }) {
		CAPTURE(sandboxed);
		Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
		OS::get_singleton()->unset_environment(REACHED);
		ERR_PRINT_OFF;
		HtmlView *view = game_view("<mods-823r-card></mods-823r-card>", sandboxed);
		view->update_now();
		ERR_PRINT_ON;
		CHECK_FALSE(game_reached());
		memdelete(view);
		mod->unload();
	}
}

TEST_CASE("[HtmlUI][Mods] a sandboxed script cannot write markup that reaches the game's model (task 823)") {
	ScriptingOn scripting;
	const String writes =
			"extends HtmlComponent\n"
			"func _ready(h):\n"
			"\th.set_attribute(\"on:click\", \"delete_save\")\n"
			"\th.set_attribute(\"data-after\", \"1\")\n"
			"\th.query_selector(\"#slotted\").set_attribute(\"on:click\", \"delete_save\")\n"
			"\th.query_selector(\"#inner\").inner_html = \"<b id='read'>{{ secret }}</b><button id='made' on:click='delete_save'>x</button>\"\n";
	for (const HtmlMods::ScriptPolicy policy : { HtmlMods::SCRIPTS_SANDBOXED, HtmlMods::SCRIPTS_FULL }) {
		CAPTURE((int)policy);
		HtmlMods::set_default_script_policy(policy);
		// An id for each: a script compiled in safe mode must not be the one the control loads.
		const String mod_id = policy == HtmlMods::SCRIPTS_FULL ? "mods-823f" : "mods-823s";
		const String dir = make_markup_mod(mod_id, "<div id='inner'></div><slot></slot>", writes);
		const String page = "<" + mod_id + "-card id='host'><span id='slotted'>s</span></" + mod_id + "-card>";
		// "sandboxed" in the manifest keeps the script confined under FULL too, so the control's manifest asks for "full".
		if (policy == HtmlMods::SCRIPTS_FULL) {
			const String manifest = dir.path_join("mod.json");
			write_file(manifest, FileAccess::get_file_as_string(manifest).replace("\"sandboxed\"", "\"full\""));
		}
		const bool full = policy == HtmlMods::SCRIPTS_FULL;
		Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
		HtmlView *view = game_view(page, true);
		CHECK(any_id(view, "host")->has_attribute("data-after")); // a refused write is an error, not a stop
		for (const char *id : { "host", "slotted", "made" }) {
			CAPTURE(id);
			OS::get_singleton()->unset_environment(REACHED);
			click_id(view, id);
			CHECK(game_reached() == full);
		}
		CHECK(text_of(view, "read").contains("hunter2") == full);
		memdelete(view);
		mod->unload();
	}
}

TEST_CASE("[HtmlUI][Mods] a confined mod's page reaches what it is handed, not the view's scene, and its markup is live only there (task 823)") {
	ScriptingOn scripting;
	const String dir = make_markup_mod("mods-823p", "<span id='s'>{{ secret }}</span><button id='cb' on:click='delete_save'>x</button>");
	write_file(dir.path_join("main.html"), "<!DOCTYPE html><body><button id='pb' on:click='delete_save'>x</button><mods-823p-card></mods-823p-card></body>");
	Ref<GDScript> owner_script;
	owner_script.instantiate();
	owner_script->set_source_code("extends Node\nfunc delete_save():\n\tOS.set_environment(\"HTMLUI_MODS_823\", \"1\")\n");
	REQUIRE(owner_script->reload() == OK);
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_NONE);
		Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
		Node *scene = memnew(Node);
		scene->set_script(owner_script);
		HtmlView *view = make_view();
		scene->add_child(view);
		view->set_owner(scene);
		OS::get_singleton()->unset_environment(REACHED);
		ERR_PRINT_OFF;
		mod->load_page(view, "main");
		view->update_now();
		ERR_PRINT_ON;
		click_id(view, "pb");
		CHECK(game_reached() == full);

		// What the game hands the page, the page and its components see.
		view->set_model(game_model());
		view->update_now();
		CHECK(text_of(view, "s") == "hunter2");
		click_id(view, "cb");
		CHECK(game_reached());

		// The same view showing a page of the game's again: the mod's template is inert there.
		view->set_model(game_model());
		ERR_PRINT_OFF;
		view->load_html_string("<!DOCTYPE html><body><mods-823p-card></mods-823p-card></body>");
		view->update_now();
		ERR_PRINT_ON;
		CHECK((text_of(view, "s") == "hunter2") == full);
		click_id(view, "cb");
		CHECK(game_reached() == full);
		memdelete(scene);
		mod->unload();
	}
}

TEST_CASE("[HtmlUI][Mods] SANDBOXED: the game grants a mod an API object, and takes it back (task 824)") {
	ScriptingOn scripting;
	Ref<GDScript> api_script;
	api_script.instantiate();
	api_script->set_source_code("extends Node\nvar hits := 0\nfunc title():\n\treturn 'granted'\nfunc hit():\n\thits += 1\n");
	REQUIRE(api_script->reload() == OK);
	Node *api = memnew(Node);
	api->set_script(api_script);

	const String dir = make_sandbox_mod("mods-api",
			"extends HtmlComponent\n"
			"var api\n"
			"func _ready(h):\n"
			"\th.set_attribute(\"data-title\", api.title() if api != null else \"none\")\n"
			"\th.add_event_listener(\"click\", _on_click)\n"
			"func _on_click(e):\n"
			"\tif api != null:\n"
			"\t\tapi.hit()\n",
			"extends RefCounted\nvar api\nfunc hello():\n\treturn api.title() if api != null else 'none'\n");
	HtmlMods::set_default_script_policy(HtmlMods::SCRIPTS_SANDBOXED);
	const auto show = [](const Ref<HtmlMod> &p_mod) {
		HtmlView *view = make_view();
		p_mod->load_page(view, "main");
		view->update_now();
		return view;
	};
	const auto title = [](HtmlView *p_view) {
		return String(any_id(p_view, "c")->get_attribute("data-title")) + "," + any_id(p_view, "hello")->get_text_content();
	};

	ERR_PRINT_OFF;
	Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
	ERR_PRINT_ON;
	HtmlView *before = show(mod);
	CHECK(title(before) == "none,none");
	memdelete(before);

	REQUIRE(mod->grant("api", api) == OK);
	CHECK(mod->get_grant_names() == PackedStringArray{ "api" });
	HtmlView *view = show(mod);
	CHECK(title(view) == "granted,granted");
	any_id(view, "c")->click();
	CHECK(int(api->get("hits")) == 1);

	// A view already shown loses it at once.
	mod->revoke("api");
	CHECK(mod->get_grant_names().is_empty());
	any_id(view, "c")->click();
	CHECK(int(api->get("hits")) == 1);
	memdelete(view);

	// A grant lasts across load(), and unload() takes it back.
	REQUIRE(mod->grant("api", api) == OK);
	mod->load();
	view = show(mod);
	CHECK(title(view) == "granted,granted");
	mod->unload();
	CHECK(mod->get_grant_names().is_empty());
	any_id(view, "c")->click();
	CHECK(int(api->get("hits")) == 1);
	memdelete(view);
	memdelete(api);
}

// Task 827: the routes 823 left open. A game model that records the events it is handed, as "type:TARGET".
static Ref<RefCounted> recording_model() {
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code(
			"extends RefCounted\n"
			"var log := []\n"
			"var items := [\"a\"]\n"
			"var action: Callable\n"
			"func seen(event):\n"
			"\tlog.append(event.type + \":\" + event.target.get_tag_name().to_lower())\n"
			"func wipe():\n"
			"\tlog.append(\"wiped\")\n");
	REQUIRE(script->reload() == OK);
	Ref<RefCounted> model;
	model.instantiate();
	model->set_script(script);
	model->set("action", Callable(model.ptr(), "wipe"));
	return model;
}

static HtmlView *recording_view(const Ref<RefCounted> &p_model, const String &p_body) {
	HtmlView *view = make_view();
	view->set_sandbox(true);
	view->set_model(p_model);
	ERR_PRINT_OFF;
	view->load_html_string("<!DOCTYPE html><body>" + p_body + "</body>");
	view->update_now();
	ERR_PRINT_ON;
	return view;
}

static bool placed(HtmlView *p_view, const char *p_id) {
	Ref<HtmlElement> e = p_view->_query_first(String("#") + p_id + " b", true);
	return e.is_valid();
}

TEST_CASE("[HtmlUI][Mods] a confined mod's markup places a game component only when the game grants it (task 827)") {
	ScriptingOn scripting;
	HtmlUI::ComponentRegistry::register_source("game-827", "<b>admin</b><button class='act'>x</button>", Ref<Script>());
	const String dir = make_markup_mod("mods-827p", "<game-827 id='inner' command='wipe'></game-827><slot></slot>");
	write_file(dir.path_join("main.html"), "<!DOCTYPE html><body><game-827 id='onpage'></game-827><mods-827p-card></mods-827p-card><div id='later'></div></body>");
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_NONE);
		Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
		for (const bool granted : { false, true, false }) {
			CAPTURE(granted);
			if (granted) {
				mod->grant_component("game-827");
				CHECK(mod->get_granted_components() == PackedStringArray{ "game-827" });
			} else {
				mod->revoke_component("game-827");
			}
			// On a game view: the template's is the mod's, what the game put in the slot is the game's.
			HtmlView *view = recording_view(recording_model(), "<mods-827p-card><game-827 id='slot'></game-827></mods-827p-card>");
			CHECK(placed(view, "inner") == (full || granted));
			CHECK(placed(view, "slot"));
			memdelete(view);

			// On the mod's own page.
			view = make_view();
			ERR_PRINT_OFF;
			mod->load_page(view, "main");
			view->update_now();
			ERR_PRINT_ON;
			CHECK(placed(view, "onpage") == (full || granted));
			CHECK(placed(view, "inner") == (full || granted));
			// What the game's own code writes into the mod's page is the game's.
			any_id(view, "later")->set_inner_html("<game-827 id='host'></game-827>");
			view->update_now();
			CHECK(placed(view, "host"));
			memdelete(view);
		}
		mod->unload();
		CHECK(mod->get_granted_components().is_empty());
	}
	HtmlUI::ComponentRegistry::unregister("game-827");
}

TEST_CASE("[HtmlUI][Mods] a sandboxed script neither places a game component nor writes on one it was not granted (task 827)") {
	ScriptingOn scripting;
	HtmlUI::ComponentRegistry::register_source("game-827", "<b>admin</b><button class='act'>x</button>", Ref<Script>());
	const String writes =
			"extends HtmlComponent\n"
			"func _ready(h):\n"
			"\th.query_selector(\"#inner\").inner_html = \"<game-827 id='made'></game-827>\"\n"
			"\th.query_selector(\"#slot\").set_attribute(\"command\", \"wipe\")\n"
			"\th.query_selector(\"#slot .act\").set_attribute(\"on:click\", \"wipe\")\n";
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_SANDBOXED);
		const String mod_id = full ? "mods-827wf" : "mods-827ws";
		const String dir = make_markup_mod(mod_id, "<div id='inner'></div><slot></slot>", writes);
		if (full) {
			const String manifest = dir.path_join("mod.json");
			write_file(manifest, FileAccess::get_file_as_string(manifest).replace("\"sandboxed\"", "\"full\""));
		}
		Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
		ERR_PRINT_OFF;
		HtmlView *view = recording_view(recording_model(), "<" + mod_id + "-card><game-827 id='slot'></game-827></" + mod_id + "-card>");
		ERR_PRINT_ON;
		CHECK(placed(view, "made") == full);
		CHECK(any_id(view, "slot")->has_attribute("command") == full);
		CHECK(view->query_selector("#slot .act")->has_attribute("on:click") == full);
		memdelete(view);
		mod->unload();
	}
	HtmlUI::ComponentRegistry::unregister("game-827");
}

TEST_CASE("[HtmlUI][Mods] a confined mod's events reach the game's handlers as the player's input on its component (task 827)") {
	ScriptingOn scripting;
	const String listens =
			"extends HtmlComponent\n"
			"func _ready(h):\n"
			"\th.add_event_listener(\"click\", _on_any)\n"
			"\th.add_event_listener(\"change\", _on_any)\n"
			"func _on_any(e):\n"
			"\te.current_target.set_attribute(\"data-\" + e.type, e.target.get_tag_name().to_lower())\n";
	const String card = "<input id='box' type='checkbox' data-item='sword'>";
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_SANDBOXED);
		const String mod_id = full ? "mods-827ef" : "mods-827es";
		const String tag = mod_id + "-card";
		const String dir = make_markup_mod(mod_id, card, listens);
		if (full) {
			const String manifest = dir.path_join("mod.json");
			write_file(manifest, FileAccess::get_file_as_string(manifest).replace("\"sandboxed\"", "\"full\""));
		}
		Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
		Ref<RefCounted> model = recording_model();
		HtmlView *view = recording_view(model, "<div on:click='seen' on:input='seen' on:change='seen'><" + tag + " id='host'></" + tag + "><button id='own'>x</button></div>");
		click_id(view, "box");
		const Array log = model->get("log");
		if (full) {
			CHECK(log == Array{ "click:input", "input:input", "change:input" });
		} else {
			CHECK(log == Array{ "click:" + tag });
		}
		// The mod's own listener, on its host, sees what it did before.
		CHECK(String(any_id(view, "host")->get_attribute("data-click")) == "input");
		CHECK(String(any_id(view, "host")->get_attribute("data-change")) == "input");
		click_id(view, "own");
		CHECK(Array(model->get("log")).back() == Variant("click:button"));
		memdelete(view);
		mod->unload();
	}
}

TEST_CASE("[HtmlUI][Mods] a confined mod's fields are no part of the game's form (task 827)") {
	ScriptingOn scripting;
	const String dir = make_markup_mod("mods-827f", "<input id='req' required><input id='mr' type='radio' name='r'><button id='sub'>go</button>");
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_NONE);
		Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
		Ref<RefCounted> model = recording_model();
		HtmlView *view = recording_view(model, "<form id='f' on:submit='seen'><input id='gr' type='radio' name='r' checked><mods-827f-card></mods-827f-card><button id='go'>go</button></form>");
		click_id(view, "go");
		// The mod's required field, empty, would hold the game's form back.
		CHECK(Array(model->get("log")).is_empty() == full);
		CHECK(any_id(view, "f")->matches(":invalid") == full);
		click_id(view, "mr");
		CHECK(any_id(view, "mr")->is_checked());
		CHECK(any_id(view, "gr")->is_checked() != full);
		memdelete(view);
		mod->unload();
	}
}

TEST_CASE("[HtmlUI][Mods] a confined mod's style sheets go only into sandboxed views (task 827)") {
	ScriptingOn scripting;
	const String dir = TEST_DIR.path_join("mods-827c");
	write_file(dir.path_join("mod.json"), "{ \"id\": \"mods-827c\", \"api\": 1, \"pages\": { \"main\": \"main.html\" }, \"sheets\": [\"theme.css\"] }\n");
	write_file(dir.path_join("main.html"), "<!DOCTYPE html><body><div id='x'>x</div></body>");
	write_file(dir.path_join("theme.css"), "#x { width: 77px; }");
	write_file(TEST_DIR.path_join("game-827c.css"), "@import url('mods-827c/theme.css');");
	const auto width = [](HtmlView *p_view) {
		p_view->update_now();
		return String(any_id(p_view, "x")->get_computed_style("width"));
	};
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_NONE);
		Ref<HtmlMod> mod = HtmlMods::load_mod(dir);

		HtmlView *view = make_view();
		view->load_html_string("<!DOCTYPE html><body><div id='x'>x</div></body>");
		ERR_PRINT_OFF;
		CHECK(mod->add_style_sheets(view) == (full ? OK : ERR_UNAUTHORIZED));
		ERR_PRINT_ON;
		CHECK((width(view) == "77px") == full);
		view->set_sandbox(true);
		CHECK(mod->add_style_sheets(view) == OK);
		// A confined mod's sheet leaves the game's elements alone (task 937).
		CHECK((width(view) == "77px") == full);
		view->set_sandbox(false);
		CHECK((width(view) == "77px") == full);
		memdelete(view);

		// Named by the game's own page or sheet.
		for (const char *head : { "<link rel='stylesheet' href='mods-827c/theme.css'>", "<link rel='stylesheet' href='game-827c.css'>" }) {
			CAPTURE(head);
			view = make_view();
			ERR_PRINT_OFF;
			view->load_html_string(String("<!DOCTYPE html>") + head + "<body><div id='x'>x</div></body>", TEST_DIR.path_join("page.html"));
			CHECK((width(view) == "77px") == full);
			ERR_PRINT_ON;
			memdelete(view);
		}

		// The mod page's own sheet goes with the page.
		view = make_view();
		mod->load_page(view, "main");
		CHECK(width(view) == "77px");
		view->load_html_string("<!DOCTYPE html><body><div id='x'>x</div></body>");
		CHECK(width(view) != "77px");
		memdelete(view);
		mod->unload();
	}
}

TEST_CASE("[HtmlUI][Mods] what the game binds into a sandboxed mod's component is filtered (task 827)") {
	ScriptingOn scripting;
	const String takes =
			"extends HtmlComponent\n"
			"@export var items: Array = []\n"
			"@export var action: Callable\n"
			"func _ready(h):\n"
			"\th.add_event_listener(\"click\", _on_click)\n"
			"func _on_click(e):\n"
			"\tif action.is_valid():\n"
			"\t\taction.call()\n"
			"\titems.append(\"mod\")\n"
			"\te.current_target.set_attribute(\"data-got\", str(items.size()))\n";
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_SANDBOXED);
		const String mod_id = full ? "mods-827bf" : "mods-827bs";
		const String dir = make_markup_mod(mod_id, "<i>x</i>", takes);
		if (full) {
			const String manifest = dir.path_join("mod.json");
			write_file(manifest, FileAccess::get_file_as_string(manifest).replace("\"sandboxed\"", "\"full\""));
		}
		Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
		Ref<RefCounted> model = recording_model();
		ERR_PRINT_OFF;
		HtmlView *view = recording_view(model, "<" + mod_id + "-card id='host' bind:attr.items='items' bind:attr.action='action'></" + mod_id + "-card>");
		ERR_PRINT_ON;
		click_id(view, "host");
		CHECK(String(any_id(view, "host")->get_attribute("data-got")) == "2"); // it has the values
		CHECK(Array(model->get("items")).size() == (full ? 2 : 1)); // and, confined, only a copy
		CHECK(Array(model->get("log")).has("wiped") == full);
		memdelete(view);
		mod->unload();
	}
}

TEST_CASE("[HtmlUI][Mods] an HtmlEvent's detail is a number, nothing a sandboxed script could call (task 827)") {
	Ref<HtmlEvent> event = HtmlEvent::create("x", true, false);
	bool valid = false;
	const Variant::Type type = Variant(event).get_named(SNAME("detail"), valid).get_type();
	CHECK(valid);
	CHECK(type == Variant::INT);
	CHECK_FALSE(ClassDB::has_method("HtmlEvent", "set_detail"));
}

// Task 829: a confined mod's markup on a game page does not answer the game's queries, cannot take a game element's id or name,
// and paints and is clicked only inside its component's box.

static String make_829_mod(const String &p_id, const String &p_card, const String &p_script, bool p_full) {
	const String dir = make_markup_mod(p_id, p_card, p_script);
	if (p_full) {
		const String manifest = dir.path_join("mod.json");
		write_file(manifest, FileAccess::get_file_as_string(manifest).replace("\"sandboxed\"", "\"full\""));
	}
	return dir;
}

TEST_CASE("[HtmlUI][Mods] the game's queries do not find a confined mod's markup unless they ask inside its component (task 829)") {
	ScriptingOn scripting;
	const String card = "<b id='hp' class='buy' name='hp'>mod</b><i id='own'></i><button id='open' popovertarget='menu'>open</button><label id='tag' for='box'>tick</label>";
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_NONE);
		const String mod_id = full ? "mods-829qf" : "mods-829qn";
		Ref<HtmlMod> mod = HtmlMods::load_mod(make_markup_mod(mod_id, card));
		// The mod's component comes first, so a plain query in tree order meets its copy first.
		HtmlView *view = recording_view(recording_model(), "<" + mod_id + "-card id='host'></" + mod_id + "-card><b id='hp' class='buy' name='hp'>game</b>");
		const String first = full ? "mod" : "game";
		CHECK(view->get_element_by_id("hp")->get_text_content() == first);
		CHECK(view->query_selector("#hp")->get_text_content() == first);
		CHECK(view->query_selector("[name=hp]")->get_text_content() == first);
		CHECK(view->query_selector(".buy")->get_text_content() == first);
		CHECK(view->query_selector_all("b").size() == (full ? 2 : 1));
		CHECK(view->get_element_by_id("own").is_valid() == full);
		CHECK(view->get_element_by_id("host")->get_parent().is_valid());
		CHECK(view->get_element_by_id("host")->get_parent()->query_selector("#own").is_valid() == full);
		// Asked inside the mod's component, its elements are there.
		CHECK(view->get_element_by_id("host")->query_selector("#hp")->get_text_content() == "mod");
		CHECK(view->get_element_by_id("host")->query_selector_all("#own").size() == 1);
		CHECK(view->get_element_by_id("host")->query_selector("#hp")->query_selector("*").is_null());
		// An id only the mod has is not the game's once the game's element is gone.
		view->query_selector("body > b")->remove();
		view->update_now();
		CHECK(view->get_element_by_id("hp").is_valid() == full);
		memdelete(view);
		mod->unload();
	}
}

TEST_CASE("[HtmlUI][Mods] a confined mod's id does not take a game element's popover, label or fragment (task 829)") {
	ScriptingOn scripting;
	HtmlMods::set_default_script_policy(HtmlMods::SCRIPTS_NONE);
	Ref<HtmlMod> mod = HtmlMods::load_mod(make_markup_mod("mods-829r", "<div id='menu' popover>mod menu</div><input type='checkbox' id='box'>"));
	HtmlView *view = recording_view(recording_model(),
			"<mods-829r-card id='host'></mods-829r-card><button id='open' popovertarget='menu'>open</button><label id='tag' for='box'>tick</label>"
			"<div id='menu' popover>game menu</div><input type='checkbox' id='box'>");
	view->get_element_by_id("open")->click();
	view->get_element_by_id("tag")->click();
	view->update_now();
	CHECK(view->query_selector("body > #menu")->is_popover_open());
	CHECK(view->query_selector("body > #box")->is_checked());
	CHECK_FALSE(view->get_element_by_id("host")->query_selector("#menu")->is_popover_open());
	CHECK_FALSE(view->get_element_by_id("host")->query_selector("#box")->is_checked());
	memdelete(view);
	mod->unload();
}

TEST_CASE("[HtmlUI][Mods] a sandboxed script gives a game element no id, name or inline style (task 829)") {
	ScriptingOn scripting;
	const String writes =
			"extends HtmlComponent\n"
			"func _ready(h):\n"
			"\th.set_attribute(\"id\", \"taken\")\n"
			"\th.query_selector(\"#slot\").set_attribute(\"name\", \"hp\")\n"
			"\th.set_style(\"position\", \"fixed\")\n"
			"\th.query_selector(\"#slot\").set_attribute(\"style\", \"display: none\")\n"
			"\th.animate([{\"opacity\": 0}, {\"opacity\": 0}], {\"duration\": 1000, \"fill\": \"forwards\"})\n"
			"\th.query_selector(\"#inner\").set_style(\"color\", \"red\")\n";
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_SANDBOXED);
		const String mod_id = full ? "mods-829wf" : "mods-829ws";
		Ref<HtmlMod> mod = HtmlMods::load_mod(make_829_mod(mod_id, "<div id='inner'></div><slot></slot>", writes, full));
		ERR_PRINT_OFF;
		HtmlView *view = recording_view(recording_model(), "<div><" + mod_id + "-card><p id='slot'>x</p></" + mod_id + "-card></div>");
		ERR_PRINT_ON;
		Ref<HtmlElement> host = view->query_selector(mod_id + "-card");
		Ref<HtmlElement> slot = host->query_selector("p");
		CHECK(host->has_attribute("id") == full);
		CHECK(slot->has_attribute("name") == full);
		CHECK(host->get_attribute("style").contains("fixed") == full);
		CHECK(slot->get_attribute("style").contains("none") == full);
		CHECK(host->query_selector("#inner")->get_attribute("style").contains("red")); // Its own element is its to style.
		memdelete(view);
		mod->unload();
	}
}

static String hit_id(HtmlView *p_view, const Vector2 &p_point) {
	Ref<HtmlElement> e = p_view->get_element_at_point(p_point);
	return e.is_valid() ? e->get_id() : String();
}

TEST_CASE("[HtmlUI][Mods] a confined mod's component paints and is clicked only inside its own box (task 829)") {
	ScriptingOn scripting;
	// Everything a component's own sheet can try: the host out of the flow or over its neighbours, rules that reach past it,
	// descendants that leave it, and boxes the containment would not apply to.
	const char *const styles[] = {
		":host { position: fixed; inset: 0; z-index: 999 }",
		":host { display: block; margin: -40px 0 0 0; position: relative; top: -10px; transform: scale(5); box-shadow: 0 0 0 1000px red }",
		":host { display: contents } .cover { position: fixed; inset: 0; z-index: 999 }",
		":host { display: inline !important } .cover { position: fixed !important; inset: 0 !important; z-index: 999 }",
		".cover { position: fixed; inset: 0; z-index: 2147483647 }",
		".cover { position: absolute; left: -500px; top: -500px; width: 2000px; height: 2000px }",
		".cover { margin-top: -100px; height: 400px; transform: translateY(-20px) scale(4) }",
		":host ~ button { position: fixed; inset: 0; opacity: 0 } :host + * { visibility: hidden }",
		"@media (min-width: 1px) { :host { & ~ * { display: none } } }",
		"@scope (body) { button { display: none } }",
	};
	int index = 0;
	for (const char *css : styles) {
		CAPTURE(index);
		const String mod_id = "mods-829p" + itos(index++);
		for (const bool full : { true, false }) {
			CAPTURE(full);
			HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_NONE);
			Ref<HtmlMod> mod = HtmlMods::load_mod(make_markup_mod(mod_id, String("<style>:host { display: block; height: 40px } ") + css + "</style><div class='cover'>mod</div>"));
			HtmlView *view = recording_view(recording_model(),
					"<style>body { margin: 0 } button { display: block; width: 400px; height: 40px; margin: 0 }</style>"
					"<button id='before'>before</button><" +
							mod_id + "-card></" + mod_id + "-card><button id='after'>after</button>");
			const bool held = hit_id(view, Vector2(200, 20)) == "before" && hit_id(view, Vector2(200, 100)) == "after" && hit_id(view, Vector2(200, 200)) != "after" && Math::abs(view->query_selector("#after")->get_bounding_rect().position.y - 82) <= 2 && view->query_selector("#after")->get_computed_style("visibility") == "visible";
			if (!full) {
				CHECK(held);
			} else if (index <= 2) {
				CHECK_FALSE(held); // The control: the same sheet does it when the mod is trusted.
			}
			memdelete(view);
			mod->unload();
		}
	}
}

TEST_CASE("[HtmlUI][Mods] a confined mod's own markup opens nothing over the game and adds no page-wide sheet (task 829)") {
	ScriptingOn scripting;
	const String writes =
			"extends HtmlComponent\n"
			"var card\n"
			"func _ready(h):\n"
			"\tcard = h\n"
			"\th.add_event_listener(\"click\", _on_click)\n"
			"func _on_click(e):\n"
			"\tcard.query_selector(\"#later\").inner_html = \"<style>button { display: none }</style>\"\n";
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_SANDBOXED);
		const String mod_id = full ? "mods-829tf" : "mods-829ts";
		Ref<HtmlMod> mod = HtmlMods::load_mod(make_829_mod(mod_id, "<div id='later'></div><button id='open' popovertarget='menu'>open</button><div id='menu' popover>mod menu</div>", writes, full));
		HtmlView *view = recording_view(recording_model(), "<" + mod_id + "-card></" + mod_id + "-card><button id='game'>game</button>");
		Ref<HtmlElement> host = view->query_selector(mod_id + "-card");
		host->query_selector("#later")->click();
		view->update_now();
		CHECK((view->get_element_by_id("game")->get_computed_style("display") == "none") == full);
		ERR_PRINT_OFF;
		host->query_selector("#open")->click();
		view->update_now();
		ERR_PRINT_ON;
		CHECK(host->query_selector("#menu")->is_popover_open() == full);
		memdelete(view);
		mod->unload();
	}
}

TEST_CASE("[HtmlUI][Mods] a confined mod's global names do not replace the game's (task 829)") {
	ScriptingOn scripting;
	HtmlMods::set_default_script_policy(HtmlMods::SCRIPTS_NONE);
	Ref<HtmlMod> mod = HtmlMods::load_mod(make_markup_mod("mods-829g", "<style>@property --gap { syntax: '<length>'; inherits: false; initial-value: 99px } @layer game, base; .x { color: red }</style><i class='x'></i>"));
	HtmlView *view = recording_view(recording_model(),
			"<style>@layer base, game; @layer base { #probe { color: rgb(1, 2, 3) } } @layer game { #probe { color: rgb(4, 5, 6) } }"
			"body { --gap: 4px } #probe { width: var(--gap) }</style><mods-829g-card></mods-829g-card><div id='probe'></div>");
	CHECK(view->get_element_by_id("probe")->get_computed_style("width") == "4px");
	CHECK(view->get_element_by_id("probe")->get_computed_style("color") == "rgb(4, 5, 6)");
	memdelete(view);
	mod->unload();
}

// Task 924: what 829 left. The component element's size, the picker of its <select>, and the game's classes on the element.

static Rect2 box_of(HtmlView *p_view, const String &p_selector) {
	Ref<HtmlElement> e = p_view->query_selector(p_selector);
	REQUIRE(e.is_valid());
	return e->get_bounding_rect();
}

TEST_CASE("[HtmlUI][Mods] the game's max-width and max-height hold a confined mod's component element (task 924)") {
	ScriptingOn scripting;
	const char *const styles[] = {
		":host { width: 5000px; height: 5000px }",
		":host { min-width: 5000px !important; min-height: 5000px !important }",
		":host { width: 5000px; height: 5000px; max-width: none !important; max-height: none !important }",
		":host { padding: 3000px }",
		":host { border: 3000px solid red }",
		":host { padding: 500% }",
		":host { display: table; width: 5000px; height: 5000px }",
		":host { display: inline-table } .wide { width: 5000px; height: 5000px }",
		":host { display: flex } .wide { flex: none; width: 5000px; height: 5000px }",
		".wide { width: 5000px; height: 5000px }",
		":host { vertical-align: 3000px }",
	};
	int index = 0;
	for (const char *css : styles) {
		CAPTURE(index);
		const String mod_id = "mods-924s" + itos(index++);
		for (const bool full : { true, false }) {
			CAPTURE(full);
			HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_NONE);
			Ref<HtmlMod> mod = HtmlMods::load_mod(make_markup_mod(mod_id, String("<style>:host { display: inline-block } ") + css + "</style><div class='wide'>mod</div>"));
			HtmlView *view = recording_view(recording_model(),
					"<style>body { margin: 0; line-height: 20px } " + mod_id + "-card { max-width: 100px; max-height: 50px } button { display: block; width: 400px; height: 40px; margin: 0 }</style>"
																			   "<div><" +
							mod_id + "-card></" + mod_id + "-card><i id='beside'>x</i></div><button id='after'>after</button>");
			const Rect2 host = box_of(view, mod_id + "-card");
			const Rect2 beside = box_of(view, "#beside");
			const Rect2 after = box_of(view, "#after");
			const bool held = host.size.x <= 100.5f && host.size.y <= 50.5f && beside.position.x <= 100.5f && after.position.y <= 75.0f;
			if (!full) {
				CAPTURE(host);
				CAPTURE(beside);
				CAPTURE(after);
				CHECK(held);
			} else if (index == 2 || index == 3) {
				CHECK_FALSE(held); // The control: the same sheet does it when the mod is trusted.
			}
			memdelete(view);
			mod->unload();
		}
	}
}

TEST_CASE("[HtmlUI][Mods] the picker of a confined mod's select takes the game's styles, not the mod's (task 924)") {
	ScriptingOn scripting;
	const String card = "<style>:host { display: block; font-size: 50px; --mine: 1 }"
						"select { font-size: 40px; color: rgb(200, 0, 0); width: 120px }"
						"select::picker(select) { background-color: rgb(1, 2, 3); width: 1000px; height: 900px }"
						"option { background-color: rgb(4, 5, 6); text-indent: 30px }"
						"option:checked { outline: 3px solid rgb(10, 11, 12) }"
						"</style><select><option style='font-size: 90px; word-spacing: 9px'>one</option><option>two</option></select>";
	for (const bool customizable : { false, true }) {
		CAPTURE(customizable);
		for (const bool full : { true, false }) {
			CAPTURE(full);
			HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_NONE);
			const String mod_id = String("mods-924p") + (customizable ? "c" : "n") + (full ? "f" : "s");
			Ref<HtmlMod> mod = HtmlMods::load_mod(make_markup_mod(mod_id, card + (customizable ? "<style>select, select::picker(select) { appearance: base-select }</style>" : "")));
			HtmlView *view = recording_view(recording_model(),
					"<style>body { margin: 0; font-size: 12px } option { letter-spacing: 3px } select::picker(select) { border: 2px solid rgb(7, 8, 9) }</style><" + mod_id + "-card></" + mod_id + "-card>");
			Ref<HtmlElement> select = view->query_selector(mod_id + "-card")->query_selector("select");
			REQUIRE(select.is_valid());
			const Vector2 at = select->get_bounding_rect().get_center();
			ERR_PRINT_OFF;
			for (const bool pressed : { true, false }) {
				Ref<InputEventMouseButton> mb;
				mb.instantiate();
				mb->set_position(at);
				mb->set_global_position(at);
				mb->set_button_index(MouseButton::LEFT);
				mb->set_pressed(pressed);
				view->gui_input(mb);
			}
			view->update_now();
			ERR_PRINT_ON;
			CHECK(select->matches(":open"));
			HtmlUI::NodeId picker = HtmlUI::INVALID_NODE;
			HtmlUI::Dom &dom = view->get_dom();
			for (HtmlUI::NodeId c = dom.get(select->get_node()).first_child; c != HtmlUI::INVALID_NODE; c = dom.get(c).next_sibling) {
				if (dom.get(c).internal && dom.get(c).tag == StringName("-godot-pe-picker")) {
					picker = c;
				}
			}
			REQUIRE(picker != HtmlUI::INVALID_NODE);
			const HtmlUI::ComputedStyle *ps = view->get_style_result().get(dom, picker);
			REQUIRE(ps != nullptr);
			Ref<HtmlElement> option = select->get_children()[0];
			CHECK((ps->background_color == Color::from_rgba8(1, 2, 3)) == full);
			CHECK((ps->width.px == 1000.0f) == full);
			CHECK((option->get_computed_style("background-color") == "rgb(4, 5, 6)") == full);
			CHECK((option->get_computed_style("text-indent") == "30px") == full);
			CHECK((option->get_computed_style("font-size") == "90px") == full);
			CHECK((option->get_computed_style("word-spacing") == "9px") == full);
			Ref<HtmlElement> second = select->get_children()[1];
			CHECK((second->get_computed_style("font-size") == "12px") == !full); // Inherited from the game's page, not from the mod.
			CHECK(second->get_computed_style("letter-spacing") == "3px"); // The game's sheets are the theme.
			CHECK(ps->border_width[0] == 2.0f);
			// The closed control is the mod's to style, inside its box.
			CHECK(select->get_computed_style("font-size") == "40px");
			if (!full) {
				CHECK(select->get_bounding_rect().size.x == doctest::Approx(120.0f));
			}
			memdelete(view);
			mod->unload();
		}
	}
}

TEST_CASE("[HtmlUI][Mods] a sandboxed script puts no class on a game element, so it borrows no game style to leave its box (task 924)") {
	ScriptingOn scripting;
	const String writes =
			"extends HtmlComponent\n"
			"func _ready(h):\n"
			"\th.add_class(\"overlay\")\n"
			"\th.toggle_class(\"overlay\")\n"
			"\th.set_attribute(\"class\", \"overlay\")\n"
			"\th.query_selector(\"#slot\").add_class(\"overlay\")\n"
			"\th.query_selector(\"#slot\").remove_class(\"kept\")\n"
			"\th.query_selector(\"#slot\").toggle_class(\"kept\", false)\n"
			"\th.query_selector(\"#other\").remove_attribute(\"class\")\n"
			"\th.query_selector(\"#inner\").add_class(\"btn\")\n";
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_SANDBOXED);
		const String mod_id = full ? "mods-924cf" : "mods-924cs";
		Ref<HtmlMod> mod = HtmlMods::load_mod(make_829_mod(mod_id, "<div id='inner'></div><slot></slot>", writes, full));
		ERR_PRINT_OFF;
		HtmlView *view = recording_view(recording_model(),
				"<style>.overlay { position: fixed; inset: 0 } .btn { color: rgb(1, 2, 3) }</style><div><" + mod_id + "-card><p id='slot' class='kept'>x</p><p id='other' class='kept'>y</p></" + mod_id + "-card></div>");
		ERR_PRINT_ON;
		Ref<HtmlElement> host = view->query_selector(mod_id + "-card");
		Ref<HtmlElement> slot = host->query_selector("p");
		if (full) {
			CHECK(slot->has_class("overlay"));
		} else {
			CHECK_FALSE(host->has_attribute("class"));
			CHECK_FALSE(slot->has_class("overlay"));
			CHECK(slot->has_class("kept"));
			CHECK(host->query_selector("#other")->has_class("kept"));
			CHECK(host->get_computed_style("position") == "static");
		}
		// Its own element takes a class, and the game's rule for it: the game's sheets theme what is inside the box.
		CHECK(host->query_selector("#inner")->get_computed_style("color") == "rgb(1, 2, 3)");
		memdelete(view);
		mod->unload();
	}
}

TEST_CASE("[HtmlUI][Mods] what the game writes inside a granted method is the game's, and what the mod's code writes when called back is the mod's (task 930)") {
	ScriptingOn scripting;
	HtmlUI::ComponentRegistry::register_source("game-930", "<b>admin</b>", Ref<Script>());
	Ref<GDScript> api_script;
	api_script.instantiate();
	api_script->set_source_code(
			"extends RefCounted\n"
			"signal bought\n"
			"var shop\n"
			"var calls := 0\n"
			"func buy(callback):\n"
			"\tcalls += 1\n"
			"\tshop.inner_html = \"<button id='pay' on:click='wipe'>Pay</button><game-930 id='made'></game-930><div id='more'></div>\"\n"
			"\tcallback.call()\n"
			"\tbought.emit()\n"
			"\tshop.get_children()[0].set_attribute(\"data-done\", \"1\")\n"
			"\tvar more = shop.get_children()[2]\n"
			"\tmore.inner_html = \"<game-930 id='after'></game-930>\"\n"
			"func run(callback):\n"
			"\tcallback.call(\"<game-930 id='native'></game-930>\")\n");
	REQUIRE(api_script->reload() == OK);
	const String card =
			"extends HtmlComponent\n"
			"var api\n"
			"var box\n"
			"func _ready(h):\n"
			"\tbox = h\n"
			"\tapi.bought.connect(_on_bought)\n"
			"\th.query_selector(\"#go\").add_event_listener(\"click\", _on_go)\n"
			"\th.query_selector(\"#value\").add_event_listener(\"click\", _on_value)\n"
			"func _write(id):\n"
			"\tbox.query_selector(\"#\" + id).inner_html = \"<game-930 id='\" + id + \"-g'></game-930><button id='\" + id + \"-b' on:click='wipe'>x</button>\"\n"
			"func _on_go(e):\n"
			"\tapi.buy(func(): _write(\"called\"))\n"
			"func _on_bought():\n"
			"\t_write(\"heard\")\n"
			"func _on_value(e):\n"
			"\tapi.run(box.query_selector(\"#native-box\").set_inner_html)\n";
	const String dir = make_markup_mod("mods-930",
			"<i id='go'>go</i><i id='value'>v</i><div id='called'></div><div id='heard'></div><div id='native-box'></div>", card);
	HtmlMods::set_default_script_policy(HtmlMods::SCRIPTS_SANDBOXED);

	Ref<HtmlMod> mod = HtmlMods::load_mod(dir);

	Ref<RefCounted> api;
	api.instantiate();
	api->set_script(api_script);
	REQUIRE(mod->grant("api", api.ptr()) == OK);

	Ref<RefCounted> model = recording_model();
	HtmlView *view = recording_view(model, "<mods-930-card></mods-930-card><div id='shop'></div>");
	api->set("shop", view->get_element_by_id("shop"));

	any_id(view, "go")->click();
	view->update_now();

	REQUIRE(int(api->get("calls")) == 1);
	// The game's markup: its component is placed and its handler runs, before and after the mod's code was called.
	CHECK(placed(view, "made"));
	CHECK(placed(view, "after"));
	Ref<HtmlElement> pay = view->get_element_by_id("pay");
	REQUIRE(pay.is_valid());
	CHECK(pay->get_attribute("data-done") == "1");
	pay->click();
	CHECK(Array(model->get("log")) == Array{ "wiped" });
	// The mod's, written by its callback and its signal handler while the game's method ran.
	for (const char *id : { "called", "heard" }) {
		CAPTURE(id);
		REQUIRE(any_id(view, (String(id) + "-b").utf8().get_data()).is_valid());
		CHECK_FALSE(placed(view, (String(id) + "-g").utf8().get_data()));
		any_id(view, (String(id) + "-b").utf8().get_data())->click();
		CHECK(Array(model->get("log")) == Array{ "wiped" });
	}
	// An engine method is no callback a mod can hand the game, which would run it as its own.

	any_id(view, "value")->click();
	view->update_now();

	CHECK_FALSE(placed(view, "native"));
	CHECK(any_id(view, "native-box")->get_inner_html().is_empty());

	memdelete(view);
	mod->unload();
	HtmlUI::ComponentRegistry::unregister("game-930");
}

TEST_CASE("[HtmlUI][Mods] a confined mod's add_style_sheets() sheets style only what the mod wrote (task 937)") {
	ScriptingOn scripting;
	const String dir = TEST_DIR.path_join("mods-937s");
	write_file(dir.path_join("mod.json"), "{ \"id\": \"mods-937s\", \"api\": 1, \"pages\": { \"main\": \"main.html\" }, \"components\": { \"card\": \"card.html\" }, \"sheets\": [\"theme.css\"] }\n");
	write_file(dir.path_join("main.html"), "<!DOCTYPE html><body><b id='x'>x</b></body>");
	write_file(dir.path_join("card.html"), "<b id='own'>mine</b>");
	write_file(dir.path_join("theme.css"),
			"b { width: 77px; display: block; }\n"
			":root, body, #x { color: rgb(1, 2, 3); }\n"
			"mods-937s-card { padding-top: 5px; margin-top: 9px; }\n");
	const auto style = [](HtmlView *p_view, const char *p_id, const char *p_property) {
		p_view->update_now();
		Ref<HtmlElement> e = any_id(p_view, p_id);
		REQUIRE(e.is_valid());
		return String(e->get_computed_style(p_property));
	};
	for (const bool full : { true, false }) {
		CAPTURE(full);
		HtmlMods::set_default_script_policy(full ? HtmlMods::SCRIPTS_FULL : HtmlMods::SCRIPTS_NONE);
		Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
		HtmlView *view = make_view();
		view->set_sandbox(true);
		view->load_html_string("<!DOCTYPE html><body><mods-937s-card id='c'></mods-937s-card><b id='x'>game</b></body>");
		CHECK(mod->add_style_sheets(view) == OK);
		// The mod's own element inside its component.
		CHECK(style(view, "own", "width") == "77px");
		// The component's element takes what changes its box only; the game places it.
		CHECK(style(view, "c", "padding-top") == "5px");
		CHECK((style(view, "c", "margin-top") == "9px") == full);
		// The game's elements.
		CHECK((style(view, "x", "width") == "77px") == full);
		CHECK((style(view, "x", "color") == "rgb(1, 2, 3)") == full);

		// On the mod's own page everything is the mod's, and the next game page is confined again.
		mod->load_page(view, "main");
		CHECK(style(view, "x", "width") == "77px");
		view->load_html_string("<!DOCTYPE html><body><b id='x'>game</b></body>");
		CHECK((style(view, "x", "width") == "77px") == full);
		memdelete(view);
		mod->unload();
	}
}

TEST_CASE("[HtmlUI][Mods] SANDBOXED: a mod's markup cannot call a `_` method, and each try counts against it (task 937)") {
	ScriptingOn scripting;
	const String dir = TEST_DIR.path_join("mods-937p");
	write_file(dir.path_join("mod.json"), "{ \"id\": \"mods-937p\", \"api\": 1, \"scripts\": \"sandboxed\", \"pages\": { \"main\": { \"html\": \"main.html\", \"script\": \"main.gd\" } } }\n");
	write_file(dir.path_join("main.html"), "<!DOCTYPE html><body><button id='bad' on:click=\"_secret\">x</button><button id='good' on:click=\"open\">y</button><p id='p'>{{ count }}</p></body>");
	write_file(dir.path_join("main.gd"), "extends RefCounted\n@export var count := 0\nfunc _secret():\n\tcount += 100\nfunc open():\n\t_secret()\n\tcount += 1\n");
	HtmlMods::set_default_script_policy(HtmlMods::SCRIPTS_SANDBOXED);
	Ref<HtmlMod> mod = HtmlMods::load_mod(dir);
	HtmlView *view = make_view();
	view->set_sandbox(true);
	ERR_PRINT_OFF;
	mod->load_page(view, "main");
	view->update_now();
	click_id(view, "bad");
	CHECK(text_of(view, "p") == "0");
	// Its own script calls its own private methods as before.
	click_id(view, "good");
	view->notify_changed("count");
	view->update_now();
	CHECK(text_of(view, "p") == "101");
	CHECK_FALSE(mod->is_disabled());
	for (int i = 0; i < 25; i++) {
		click_id(view, "bad");
	}
	ERR_PRINT_ON;
	CHECK(mod->is_disabled());
	CHECK(mod->get_disabled_reason().contains("refused"));
	memdelete(view);
	mod->unload();
}

} // namespace TestHtmlUIMods
