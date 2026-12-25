/**************************************************************************/
/*  html_mods.cpp                                                         */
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

#include "html_mods.h"

#include "html_component.h"
#include "html_mods_sandbox.h"
#include "html_view.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/os.h"

// Mods (task 798, webgpu_notes/work/798_design.md). The policy tables are process-wide, like the component registry.

int HtmlMods::default_policy = -1;

Vector<HtmlMods::SourcePolicy> &HtmlMods::_sources() {
	static Vector<SourcePolicy> sources;
	return sources;
}

HashMap<String, HtmlMods::ScriptPolicy> &HtmlMods::_mods() {
	static HashMap<String, ScriptPolicy> mods;
	return mods;
}

// A folder as the tables keep it: simplified, no trailing slash (`user://` keeps its two).
static String normalise_folder(const String &p_folder) {
	String s = p_folder.strip_edges().simplify_path();
	while (s.ends_with("/") && !s.ends_with("://")) {
		s = s.left(-1);
	}
	return s;
}

static String folder_prefix(const String &p_normalised) {
	return p_normalised.ends_with("://") ? p_normalised : p_normalised + "/";
}

static HtmlMods::ScriptPolicy clamp_policy_value(int p_value) {
	return (HtmlMods::ScriptPolicy)CLAMP(p_value, (int)HtmlMods::SCRIPTS_NONE, (int)HtmlMods::SCRIPTS_FULL);
}

void HtmlMods::set_default_script_policy(ScriptPolicy p_policy) {
	default_policy = clamp_policy_value(p_policy);
}

HtmlMods::ScriptPolicy HtmlMods::get_default_script_policy() {
	if (default_policy < 0) {
		ProjectSettings *ps = ProjectSettings::get_singleton();
		default_policy = (ps && ps->has_setting("html_ui/mods/default_script_policy")) ? (int)clamp_policy_value(ps->get_setting("html_ui/mods/default_script_policy")) : (int)SCRIPTS_NONE;
	}
	return (ScriptPolicy)default_policy;
}

void HtmlMods::set_source_policy(const String &p_folder, ScriptPolicy p_policy) {
	const String folder = normalise_folder(p_folder);
	ERR_FAIL_COND_MSG(folder.is_empty(), "HtmlMods.set_source_policy(): the folder is empty.");
	Vector<SourcePolicy> &sources = _sources();
	for (int i = 0; i < sources.size(); i++) {
		if (sources[i].folder == folder) {
			sources.write[i].policy = clamp_policy_value(p_policy);
			return;
		}
	}
	SourcePolicy s;
	s.folder = folder;
	s.policy = clamp_policy_value(p_policy);
	sources.push_back(s);
}

void HtmlMods::set_mod_policy(const String &p_id, ScriptPolicy p_policy) {
	ERR_FAIL_COND_MSG(p_id.is_empty(), "HtmlMods.set_mod_policy(): the mod id is empty.");
	_mods()[p_id] = clamp_policy_value(p_policy);
}

HtmlMods::ScriptPolicy HtmlMods::get_script_policy(const String &p_id, const String &p_folder) {
	HashMap<String, ScriptPolicy>::Iterator it = _mods().find(p_id);
	if (it) {
		return it->value;
	}
	if (!p_folder.is_empty()) {
		const String folder = normalise_folder(p_folder);
		int best_length = -1;
		ScriptPolicy best = SCRIPTS_NONE;
		for (const SourcePolicy &s : _sources()) {
			if (folder.begins_with(folder_prefix(s.folder)) && s.folder.length() > best_length) {
				best_length = s.folder.length();
				best = s.policy;
			}
		}
		if (best_length >= 0) {
			return best;
		}
	}
	return get_default_script_policy();
}

static HashSet<String> &confined_folders() {
	static HashSet<String> folders;
	return folders;
}

void HtmlMods::note_confined_folder(const String &p_folder) {
	confined_folders().insert(normalise_folder(p_folder));
}

void HtmlMods::forget_confined_folder(const String &p_folder) {
	confined_folders().erase(normalise_folder(p_folder));
}

bool HtmlMods::is_confined_path(const String &p_path) {
	const String path = p_path.simplify_path();
	for (const String &folder : confined_folders()) {
		if (path.begins_with(folder_prefix(folder))) {
			return true;
		}
	}
	return false;
}

void HtmlMods::clear_policies() {
	_sources().clear();
	_mods().clear();
	default_policy = -1;
}

HtmlMods::ScriptPolicy HtmlMods::effective_policy(ScriptPolicy p_configured, bool p_web, bool p_allow_full_on_web, String *r_note) {
	if (p_configured == SCRIPTS_SANDBOXED && !HtmlUI::ModSandbox::is_available()) {
		if (r_note) {
			*r_note = "the policy is SANDBOXED, and this build has no gdscript module to confine scripts with: its scripts are not loaded.";
		}
		return SCRIPTS_NONE;
	}
	if (p_configured == SCRIPTS_FULL && p_web && !p_allow_full_on_web) {
		if (r_note) {
			*r_note = "the policy is FULL, but on the web a full script could run any JavaScript in the game's page: its scripts are not loaded. Set the project setting html_ui/mods/allow_full_on_web to allow it.";
		}
		return SCRIPTS_NONE;
	}
	return p_configured;
}

String HtmlMods::get_mods_folder() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	String folder = (ps && ps->has_setting("html_ui/mods/folder")) ? String(ps->get_setting("html_ui/mods/folder")) : String();
	return folder.is_empty() ? String("user://mods") : folder;
}

TypedArray<HtmlMod> HtmlMods::scan(const String &p_folder) {
	TypedArray<HtmlMod> result;
	const String folder = normalise_folder(p_folder.is_empty() ? get_mods_folder() : p_folder);
	Ref<DirAccess> dir = DirAccess::open(folder);
	if (dir.is_null()) {
		return result;
	}
	Vector<String> names;
	dir->list_dir_begin();
	for (String f = dir->get_next(); !f.is_empty(); f = dir->get_next()) {
		if (!f.begins_with(".") && dir->current_is_dir()) {
			names.push_back(f);
		}
	}
	dir->list_dir_end();
	names.sort();
	for (const String &n : names) {
		Ref<HtmlMod> mod = HtmlMod::read(folder.path_join(n));
		if (mod.is_valid()) {
			result.push_back(mod);
		}
	}
	return result;
}

Ref<HtmlMod> HtmlMods::load_mod(const String &p_folder) {
	Ref<HtmlMod> mod = HtmlMod::read(p_folder);
	ERR_FAIL_COND_V_MSG(mod.is_null(), Ref<HtmlMod>(), vformat("HtmlMods.load_mod(): '%s' has no mod.json.", p_folder));
	if (mod->is_valid()) {
		mod->load();
	}
	return mod;
}

void HtmlMods::_bind_methods() {
	ClassDB::bind_static_method("HtmlMods", D_METHOD("set_default_script_policy", "policy"), &HtmlMods::set_default_script_policy);
	ClassDB::bind_static_method("HtmlMods", D_METHOD("get_default_script_policy"), &HtmlMods::get_default_script_policy);
	ClassDB::bind_static_method("HtmlMods", D_METHOD("set_source_script_policy", "folder", "policy"), &HtmlMods::set_source_policy);
	ClassDB::bind_static_method("HtmlMods", D_METHOD("set_mod_script_policy", "id", "policy"), &HtmlMods::set_mod_policy);
	// Deprecated names (html_deprecation.h).
	ClassDB::bind_static_method("HtmlMods", D_METHOD("set_source_policy", "folder", "policy"), &HtmlMods::_deprecated_set_source_policy);
	ClassDB::bind_static_method("HtmlMods", D_METHOD("set_mod_policy", "id", "policy"), &HtmlMods::_deprecated_set_mod_policy);
	ClassDB::bind_static_method("HtmlMods", D_METHOD("get_script_policy", "id", "folder"), &HtmlMods::get_script_policy, DEFVAL(String()));
	ClassDB::bind_static_method("HtmlMods", D_METHOD("clear_policies"), &HtmlMods::clear_policies);
	ClassDB::bind_static_method("HtmlMods", D_METHOD("get_mods_folder"), &HtmlMods::get_mods_folder);
	ClassDB::bind_static_method("HtmlMods", D_METHOD("scan", "folder"), &HtmlMods::scan, DEFVAL(String()));
	ClassDB::bind_static_method("HtmlMods", D_METHOD("load_mod", "folder"), &HtmlMods::load_mod);
	BIND_ENUM_CONSTANT(SCRIPTS_NONE);
	BIND_ENUM_CONSTANT(SCRIPTS_SANDBOXED);
	BIND_ENUM_CONSTANT(SCRIPTS_FULL);
	BIND_CONSTANT(MOD_API_VERSION);
}

// ---------------------------------------------------------------------------------------------------------------------
// HtmlMod

static bool is_valid_name(const String &p_name, bool p_start_with_letter) {
	if (p_name.is_empty() || p_name.length() > 48) {
		return false;
	}
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		const bool letter = c >= 'a' && c <= 'z';
		const bool other = (c >= '0' && c <= '9') || c == '-' || c == '_';
		if (!(letter || other) || (i == 0 && p_start_with_letter && !letter)) {
			return false;
		}
	}
	return true;
}

static HtmlMods::ScriptPolicy policy_from_text(const String &p_text, bool &r_ok) {
	r_ok = true;
	const String t = p_text.strip_edges().to_lower();
	if (t == "none") {
		return HtmlMods::SCRIPTS_NONE;
	}
	if (t == "sandboxed") {
		return HtmlMods::SCRIPTS_SANDBOXED;
	}
	if (t == "full") {
		return HtmlMods::SCRIPTS_FULL;
	}
	r_ok = false;
	return HtmlMods::SCRIPTS_NONE;
}

String HtmlMod::_safe_path(const String &p_relative, const char *p_what, const Vector<String> &p_extensions) {
	const String rel = p_relative.strip_edges();
	if (rel.is_empty() || rel.contains("..") || rel.contains("\\") || rel.contains(":") || rel.begins_with("/")) {
		messages.push_back(vformat("%s '%s' is not a path inside the mod's folder; it is left out.", p_what, p_relative));
		return String();
	}
	if (!p_extensions.has(rel.get_extension().to_lower())) {
		messages.push_back(vformat("%s '%s' is not a %s file; it is left out.", p_what, p_relative, String(" or ").join(p_extensions)));
		return String();
	}
	const String absolute = folder.path_join(rel).simplify_path();
	if (!absolute.begins_with(folder_prefix(folder))) {
		messages.push_back(vformat("%s '%s' is not a path inside the mod's folder; it is left out.", p_what, p_relative));
		return String();
	}
	return absolute;
}

void HtmlMod::_read_entry(const Variant &p_value, const String &p_name, const char *p_what, const Vector<String> &p_html_extensions, bool p_component, HashMap<String, Entry> &r_into, Vector<String> &r_order) {
	if (!is_valid_name(p_name, false) || (p_component && !HtmlUI::ComponentRegistry::is_valid_tag(id + "-" + p_name))) {
		messages.push_back(vformat("%s name '%s' is left out: it needs lower case letters, digits, '-' and '_'.", p_what, p_name));
		return;
	}
	String html_text;
	String script_text;
	if (p_value.get_type() == Variant::STRING) {
		html_text = p_value;
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_value;
		html_text = d.get("html", "");
		script_text = d.get("script", "");
	} else {
		messages.push_back(vformat("%s '%s' is left out: it is a file name or an object with \"html\" and \"script\".", p_what, p_name));
		return;
	}
	Entry e;
	e.html = _safe_path(html_text, p_what, p_html_extensions);
	if (e.html.is_empty()) {
		return;
	}
	if (!script_text.is_empty()) {
		Vector<String> script_extensions;
		script_extensions.push_back("gd");
		script_extensions.push_back("gdb");
		e.script = _safe_path(script_text, "script", script_extensions);
	}
	r_into[p_name] = e;
	r_order.push_back(p_name);
}

bool HtmlMod::_allow_full_on_web() {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	return ps && ps->has_setting("html_ui/mods/allow_full_on_web") && bool(ps->get_setting("html_ui/mods/allow_full_on_web"));
}

void HtmlMod::_read_manifest() {
	const String text = FileAccess::get_file_as_string(folder.path_join("mod.json"));
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(text) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
		messages.push_back(vformat("mod.json is not a JSON object (line %d: %s).", json->get_error_line(), json->get_error_message()));
		return;
	}
	manifest = json->get_data();
	id = String(manifest.get("id", "")).strip_edges();
	if (!is_valid_name(id, true)) {
		messages.push_back("mod.json needs an \"id\" of lower case letters, digits, '-' and '_', starting with a letter (48 characters at most).");
		return;
	}
	name = String(manifest.get("name", id));
	version = String(manifest.get("version", "0"));
	api = (int)manifest.get("api", 1);
	if (api < 1 || api > HtmlMods::MOD_API_VERSION) {
		messages.push_back(vformat("the mod is written for mod format %d, and this engine reads format %d at most.", api, HtmlMods::MOD_API_VERSION));
		return;
	}
	valid = true;

	bool asked_ok = true;
	requested = policy_from_text(String(manifest.get("scripts", "none")), asked_ok);
	if (!asked_ok) {
		messages.push_back(vformat("\"scripts\" is '%s': use \"none\", \"sandboxed\" or \"full\". Taken as \"none\".", String(manifest.get("scripts", ""))));
	}

	Vector<String> html_extensions;
	html_extensions.push_back("html");
	html_extensions.push_back("htm");
	if (manifest.get("pages", Dictionary()).get_type() == Variant::DICTIONARY) {
		const Dictionary d = manifest["pages"];
		Array keys = d.keys();
		keys.sort();
		for (const Variant &k : keys) {
			_read_entry(d[k], String(k), "page", html_extensions, false, pages, page_order);
		}
	}
	if (manifest.get("components", Dictionary()).get_type() == Variant::DICTIONARY) {
		const Dictionary d = manifest["components"];
		Array keys = d.keys();
		keys.sort();
		for (const Variant &k : keys) {
			_read_entry(d[k], String(k), "component", html_extensions, true, components, component_order);
		}
	}
	if (manifest.get("sheets", Array()).get_type() == Variant::ARRAY) {
		Vector<String> css;
		css.push_back("css");
		for (const Variant &s : Array(manifest["sheets"])) {
			const String path = _safe_path(String(s), "style sheet", css);
			if (!path.is_empty()) {
				sheets.push_back(path);
			}
		}
	}

	bool declares_scripts = false;
	for (const KeyValue<String, Entry> &kv : pages) {
		declares_scripts = declares_scripts || !kv.value.script.is_empty();
	}
	for (const KeyValue<String, Entry> &kv : components) {
		declares_scripts = declares_scripts || !kv.value.script.is_empty();
	}

	// What the developer allows: the mod's id, its source folder, the default; then what the platform allows.
	configured = HtmlMods::get_script_policy(id, folder);
	String note;
	policy = HtmlMods::effective_policy(configured, OS::get_singleton()->has_feature("web"), _allow_full_on_web(), &note);
	scripts_ok = false;
	if (declares_scripts) {
		if (requested == HtmlMods::SCRIPTS_NONE) {
			messages.push_back("it declares scripts but \"scripts\" is \"none\": add \"scripts\": \"sandboxed\" or \"full\" to the manifest. Its scripts are not loaded.");
		} else if (policy == HtmlMods::SCRIPTS_NONE) {
			messages.push_back(note.is_empty() ? String("the policy for this mod is NONE: its scripts are not loaded.") : "its scripts are not loaded: " + note);
		} else {
			scripts_ok = policy >= requested;
			// A mod written for the sandbox is run in it, even where the developer would allow more.
			confined = MIN(policy, requested) == HtmlMods::SCRIPTS_SANDBOXED;
			if (!scripts_ok) {
				messages.push_back("it asks for scripts above what the policy allows: its scripts are not loaded.");
			}
		}
	}
}

Ref<HtmlMod> HtmlMod::read(const String &p_folder) {
	const String folder = normalise_folder(p_folder);
	if (!FileAccess::exists(folder.path_join("mod.json"))) {
		return Ref<HtmlMod>();
	}
	Ref<HtmlMod> mod;
	mod.instantiate();
	mod->folder = folder;
	mod->_read_manifest();
	return mod;
}

bool HtmlMod::_is_trusted() const {
	// The developer gives the mod the FULL policy, the platform allows it, and it is not written for the sandbox.
	return HtmlMods::effective_policy(configured, OS::get_singleton()->has_feature("web"), _allow_full_on_web()) == HtmlMods::SCRIPTS_FULL && requested != HtmlMods::SCRIPTS_SANDBOXED;
}

void HtmlMod::_register_components() {
	const bool markup_confined = !_is_trusted();
	for (const String &n : component_order) {
		const Entry &e = components[n];
		const String tag = id + "-" + n;
		if (!FileAccess::exists(e.html)) {
			messages.push_back(vformat("component '%s': '%s' does not exist; it is not registered.", n, e.html));
			continue;
		}
		const HtmlUI::ComponentDefinition *existing = HtmlUI::ComponentRegistry::find(StringName(tag));
		if (existing && existing->owner_mod != id) {
			messages.push_back(vformat("component '%s': the tag <%s> is already taken by the game or another mod; it is not registered.", n, tag));
			continue;
		}
		if (confined) {
			Ref<Script> confined_script;
			if (scripts_ok && !e.script.is_empty()) {
				String problem;
				confined_script = _confined_script(e.script, problem);
				if (confined_script.is_null()) {
					messages.push_back(vformat("component '%s': %s The component has no behaviour.", n, problem));
				}
			}
			if (grants.is_null()) {
				grants = HtmlUI::ModSandbox::make_grants();
			}
			HtmlUI::ComponentRegistry::register_sandboxed_mod(tag, e.html, confined_script, id, grants);
			tags.push_back(StringName(tag));
			continue;
		}
		String script;
		if (scripts_ok && !e.script.is_empty()) {
			if (FileAccess::exists(e.script)) {
				script = e.script;
			} else {
				messages.push_back(vformat("component '%s': its script '%s' does not exist; the component has no behaviour.", n, e.script));
			}
		}
		HtmlUI::ComponentRegistry::register_mod(tag, e.html, script, id, markup_confined);
		tags.push_back(StringName(tag));
	}
}

void HtmlMod::load() {
	if (!valid) {
		return;
	}
	_unregister_components();
	// A fresh guard: loading a mod again is how the game gives a disabled one another go.
	guard = confined ? HtmlUI::ModSandbox::make_guard(id) : Ref<RefCounted>();
	confined_scripts.clear();
	_register_components();
	if (_is_trusted()) {
		HtmlMods::forget_confined_folder(folder);
	} else {
		HtmlMods::note_confined_folder(folder);
	}
}

void HtmlMod::unload() {
	_unregister_components();
	HtmlUI::ModSandbox::revoke_all(grants);
	HtmlUI::ComponentRegistry::revoke_all_from_mod(id);
	HtmlMods::forget_confined_folder(folder);
}

Error HtmlMod::grant(const StringName &p_name, Object *p_object) {
	ERR_FAIL_COND_V_MSG(!HtmlUI::ModSandbox::is_available(), ERR_UNAVAILABLE, "HtmlMod.grant(): sandboxed scripts need the gdscript module.");
	if (grants.is_null()) {
		grants = HtmlUI::ModSandbox::make_grants();
	}
	return HtmlUI::ModSandbox::grant(grants, p_name, p_object);
}

void HtmlMod::revoke(const StringName &p_name) {
	HtmlUI::ModSandbox::revoke(grants, p_name);
}

PackedStringArray HtmlMod::get_grant_names() const {
	return HtmlUI::ModSandbox::get_grant_names(grants);
}

void HtmlMod::grant_component(const String &p_tag) {
	ERR_FAIL_COND_MSG(!valid, "HtmlMod.grant_component(): the mod is not valid.");
	ERR_FAIL_COND_MSG(!HtmlUI::ComponentRegistry::is_valid_tag(p_tag), vformat("HtmlMod.grant_component(): '%s' is not a component tag.", p_tag));
	HtmlUI::ComponentRegistry::grant_to_mod(id, StringName(p_tag.to_lower()));
}

void HtmlMod::revoke_component(const String &p_tag) {
	HtmlUI::ComponentRegistry::revoke_from_mod(id, StringName(p_tag.to_lower()));
}

PackedStringArray HtmlMod::get_granted_components() const {
	PackedStringArray result;
	for (const StringName &tag : HtmlUI::ComponentRegistry::get_granted_to_mod(id)) {
		result.push_back(tag);
	}
	result.sort();
	return result;
}

Error HtmlMod::add_style_sheets(HtmlView *p_view) {
	ERR_FAIL_NULL_V(p_view, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(!valid, ERR_INVALID_DATA, "HtmlMod.add_style_sheets(): the mod is not valid.");
	const bool confined_sheets = !_is_trusted();
	ERR_FAIL_COND_V_MSG(confined_sheets && !p_view->get_sandbox(), ERR_UNAUTHORIZED,
			vformat("HtmlMod.add_style_sheets(): the mod '%s' does not have the FULL policy, so its style sheets go only into a view with sandbox on (a url() in them could otherwise load a resource that carries a script).", id));
	for (const String &s : sheets) {
		if (FileAccess::exists(s)) {
			p_view->add_mod_stylesheet(FileAccess::get_file_as_string(s), s, confined_sheets, false, confined_sheets ? id : String(), confined_sheets ? tags : Vector<StringName>());
		} else {
			p_view->console_page_entry(HtmlUI::HtmlConsole::LEVEL_WARNING, vformat("mod '%s': style sheet '%s' does not exist.", id, s), s);
		}
	}
	return OK;
}

void HtmlMod::_unregister_components() {
	for (const StringName &t : tags) {
		const HtmlUI::ComponentDefinition *def = HtmlUI::ComponentRegistry::find(t);
		if (def && def->owner_mod == id) {
			HtmlUI::ComponentRegistry::unregister(String(t));
		}
	}
	tags.clear();
}

PackedStringArray HtmlMod::get_page_names() const {
	PackedStringArray r;
	for (const String &n : page_order) {
		r.push_back(n);
	}
	return r;
}

PackedStringArray HtmlMod::get_component_names() const {
	PackedStringArray r;
	for (const String &n : component_order) {
		r.push_back(n);
	}
	return r;
}

String HtmlMod::get_component_tag(const String &p_name) const {
	return components.has(p_name) ? id + "-" + p_name : String();
}

Ref<Script> HtmlMod::_confined_script(const String &p_path, String &r_problem) {
	HashMap<String, Ref<Script>>::Iterator found = confined_scripts.find(p_path);
	if (found) {
		return found->value;
	}
	if (guard.is_null()) {
		guard = HtmlUI::ModSandbox::make_guard(id);
	}
	if (grants.is_null()) {
		grants = HtmlUI::ModSandbox::make_grants();
	}
	Ref<Script> script = HtmlUI::ModSandbox::load_script(p_path, guard, grants, r_problem);
	if (script.is_valid()) {
		confined_scripts[p_path] = script;
	}
	return script;
}

bool HtmlMod::is_disabled() const {
	return HtmlUI::ModSandbox::is_disabled(guard);
}

String HtmlMod::get_disabled_reason() const {
	return HtmlUI::ModSandbox::get_disabled_reason(guard);
}

// A script of a mod made into the object a page's handlers resolve to. Null with r_problem set when it cannot be.
Variant HtmlMod::_instantiate_page_script(const String &p_path, String &r_problem) {
	Ref<Script> script = confined ? _confined_script(p_path, r_problem) : Ref<Script>(ResourceLoader::load(p_path));
	if (script.is_null()) {
		if (r_problem.is_empty()) {
			r_problem = vformat("its script '%s' could not be loaded.", p_path);
		}
		return Variant();
	}
	if (!script->can_instantiate()) {
		r_problem = vformat("its script '%s' cannot be instantiated (a parse error, usually).", p_path);
		return Variant();
	}
	Object *o = ClassDB::instantiate(script->get_instance_base_type());
	RefCounted *rc = Object::cast_to<RefCounted>(o);
	if (!rc) {
		if (o) {
			memdelete(o);
		}
		r_problem = vformat("its script '%s' must extend RefCounted or HtmlComponent.", p_path);
		return Variant();
	}
	Ref<RefCounted> ref(rc);
	o->set_script(script);
	return ref;
}

Error HtmlMod::load_page(HtmlView *p_view, const String &p_page) {
	ERR_FAIL_NULL_V(p_view, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(!valid, ERR_INVALID_DATA, vformat("HtmlMod.load_page(): the mod in '%s' is not valid: %s", folder, String(" ").join(messages)));
	HashMap<String, Entry>::Iterator page = pages.find(p_page);
	ERR_FAIL_COND_V_MSG(!page, ERR_DOES_NOT_EXIST, vformat("HtmlMod.load_page(): the mod '%s' has no page '%s'.", id, p_page));
	ERR_FAIL_COND_V_MSG(!FileAccess::exists(page->value.html), ERR_FILE_NOT_FOUND, vformat("HtmlMod.load_page(): '%s' does not exist.", page->value.html));

	p_view->set_sandbox(true);
	PackedStringArray roots;
	roots.push_back(folder_prefix(folder));
	p_view->set_allowed_roots(roots);
	p_view->set_component_scope(id);

	PackedStringArray problems = messages;
	Variant model;
	if (scripts_ok && !page->value.script.is_empty()) {
		String problem;
		model = _instantiate_page_script(page->value.script, problem);
		if (!problem.is_empty()) {
			problems.push_back(problem);
		}
	}
	p_view->set_model(model);
	p_view->set_next_mod_page(id, !_is_trusted());
	p_view->load_html_string(FileAccess::get_file_as_string(page->value.html), page->value.html);
	for (const String &s : sheets) {
		if (FileAccess::exists(s)) {
			// The page's sheets: they go when the view loads something else. Relative url()s resolve against the page, as before.
			p_view->add_mod_stylesheet(FileAccess::get_file_as_string(s), String(), !_is_trusted(), true);
		} else {
			problems.push_back(vformat("style sheet '%s' does not exist.", s));
		}
	}
	for (const String &m : problems) {
		p_view->console_page_entry(HtmlUI::HtmlConsole::LEVEL_WARNING, vformat("mod '%s': %s", id, m), page->value.html);
	}
	return OK;
}

void HtmlMod::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_valid"), &HtmlMod::is_valid);
	ClassDB::bind_method(D_METHOD("get_id"), &HtmlMod::get_id);
	ClassDB::bind_method(D_METHOD("get_name"), &HtmlMod::get_name);
	ClassDB::bind_method(D_METHOD("get_version"), &HtmlMod::get_version);
	ClassDB::bind_method(D_METHOD("get_folder"), &HtmlMod::get_folder);
	ClassDB::bind_method(D_METHOD("get_manifest"), &HtmlMod::get_manifest);
	ClassDB::bind_method(D_METHOD("get_requested_policy"), &HtmlMod::get_requested_policy);
	ClassDB::bind_method(D_METHOD("get_configured_policy"), &HtmlMod::get_configured_policy);
	ClassDB::bind_method(D_METHOD("get_policy"), &HtmlMod::get_policy);
	ClassDB::bind_method(D_METHOD("get_messages"), &HtmlMod::get_messages);
	ClassDB::bind_method(D_METHOD("get_page_names"), &HtmlMod::get_page_names);
	ClassDB::bind_method(D_METHOD("get_component_names"), &HtmlMod::get_component_names);
	ClassDB::bind_method(D_METHOD("get_component_tag", "name"), &HtmlMod::get_component_tag);
	ClassDB::bind_method(D_METHOD("load_page", "view", "page"), &HtmlMod::load_page);
	ClassDB::bind_method(D_METHOD("unload"), &HtmlMod::unload);
	ClassDB::bind_method(D_METHOD("grant", "name", "object"), &HtmlMod::grant);
	ClassDB::bind_method(D_METHOD("revoke", "name"), &HtmlMod::revoke);
	ClassDB::bind_method(D_METHOD("get_grant_names"), &HtmlMod::get_grant_names);
	ClassDB::bind_method(D_METHOD("grant_component", "tag"), &HtmlMod::grant_component);
	ClassDB::bind_method(D_METHOD("revoke_component", "tag"), &HtmlMod::revoke_component);
	ClassDB::bind_method(D_METHOD("get_granted_components"), &HtmlMod::get_granted_components);
	ClassDB::bind_method(D_METHOD("add_style_sheets", "view"), &HtmlMod::add_style_sheets);
	ClassDB::bind_method(D_METHOD("is_disabled"), &HtmlMod::is_disabled);
	ClassDB::bind_method(D_METHOD("get_disabled_reason"), &HtmlMod::get_disabled_reason);
}
