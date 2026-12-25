/**************************************************************************/
/*  html_mods.h                                                           */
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

#include "core/object/ref_counted.h"
#include "core/object/script_language.h"
#include "core/templates/hash_set.h"
#include "core/variant/dictionary.h"
#include "core/variant/typed_array.h"

#include "modules/html_ui/view/html_deprecation.h"

class HtmlMod;
class HtmlView;

// Mods for HTML UI pages (task 798; webgpu_notes/work/798_design.md): a mod is a folder with a `mod.json` manifest that holds pages,
// style sheets, components and scripts. The developer, never the mod, says what its scripts may do (the script policy). Pages of a mod
// are always sandboxed views; the policy is about scripts only.
class HtmlMods : public Object {
	GDCLASS(HtmlMods, Object);

public:
	enum ScriptPolicy {
		SCRIPTS_NONE, // Scripts are not loaded at all (not even compiled: a script's static initialisers run when it compiles).
		SCRIPTS_SANDBOXED, // Scripts run confined: GDScript safe mode, with limits (view/html_mods_sandbox.h).
		SCRIPTS_FULL, // Scripts run as the game's own code, with engine access.
	};

	static constexpr int MOD_API_VERSION = 1;

private:
	struct SourcePolicy {
		String folder; // Without a trailing slash.
		ScriptPolicy policy = SCRIPTS_NONE;
	};
	static Vector<SourcePolicy> &_sources();
	static HashMap<String, ScriptPolicy> &_mods();
	static int default_policy; // -1: not read from the project setting yet.

protected:
	static void _bind_methods();

public:
	static void set_default_script_policy(ScriptPolicy p_policy);
	static ScriptPolicy get_default_script_policy();
	static void set_source_policy(const String &p_folder, ScriptPolicy p_policy);
	static void set_mod_policy(const String &p_id, ScriptPolicy p_policy);
	// What the developer set for a mod: its id first, then the longest source folder that holds p_folder, then the default.
	static ScriptPolicy get_script_policy(const String &p_id, const String &p_folder = String());
	static void clear_policies();
	// The folders of the loaded mods that do not have the FULL policy: their style sheets go only into sandboxed views.
	static void note_confined_folder(const String &p_folder);
	static void forget_confined_folder(const String &p_folder);
	static bool is_confined_path(const String &p_path);
	// The policy a mod's scripts really get: a SANDBOXED needs the gdscript module, and FULL is refused on a web
	// export unless the project allows it (a full script there reaches JavaScriptBridge.eval: any JavaScript in the game's origin).
	static ScriptPolicy effective_policy(ScriptPolicy p_configured, bool p_web, bool p_allow_full_on_web, String *r_note = nullptr);
	static String get_mods_folder();
	static TypedArray<HtmlMod> scan(const String &p_folder = String());
	static Ref<HtmlMod> load_mod(const String &p_folder);

public:
	// Deprecated names (html_deprecation.h).
	static void _deprecated_set_source_policy(const String &p_folder, ScriptPolicy p_policy) {
		HtmlUI::warn_deprecated("HtmlMods.set_source_policy()", "set_source_script_policy()");
		set_source_policy(p_folder, p_policy);
	}
	static void _deprecated_set_mod_policy(const String &p_id, ScriptPolicy p_policy) {
		HtmlUI::warn_deprecated("HtmlMods.set_mod_policy()", "set_mod_script_policy()");
		set_mod_policy(p_id, p_policy);
	}
};

VARIANT_ENUM_CAST(HtmlMods::ScriptPolicy);

class HtmlMod : public RefCounted {
	GDCLASS(HtmlMod, RefCounted);

	struct Entry {
		String html; // Absolute path.
		String script; // Absolute path, empty when it has none or the policy refuses it.
	};

	String folder;
	String id;
	String name;
	String version;
	int api = 0;
	bool valid = false;
	HtmlMods::ScriptPolicy requested = HtmlMods::SCRIPTS_NONE;
	HtmlMods::ScriptPolicy configured = HtmlMods::SCRIPTS_NONE;
	HtmlMods::ScriptPolicy policy = HtmlMods::SCRIPTS_NONE;
	Dictionary manifest;
	PackedStringArray messages;
	HashMap<String, Entry> pages;
	Vector<String> page_order;
	HashMap<String, Entry> components;
	Vector<String> component_order;
	PackedStringArray sheets; // Absolute paths.
	Vector<StringName> tags; // The component tags this mod has registered.
	bool scripts_ok = false; // Its scripts may be loaded: the policy allows what the manifest asks for.
	bool confined = false; // They are loaded in safe mode: the policy or the manifest says SANDBOXED.
	Ref<RefCounted> guard; // The limits of a confined mod's scripts, shared by them all.
	HashMap<String, Ref<Script>> confined_scripts; // By path.
	Ref<RefCounted> grants; // What the game has granted to them; kept across load().

	Ref<Script> _confined_script(const String &p_path, String &r_problem);
	Variant _instantiate_page_script(const String &p_path, String &r_problem);

	static bool _allow_full_on_web();
	bool _is_trusted() const; // Its markup may be the game's own (FULL): anything else is confined (task 823).
	void _read_manifest();
	String _safe_path(const String &p_relative, const char *p_what, const Vector<String> &p_extensions);
	void _read_entry(const Variant &p_value, const String &p_name, const char *p_what, const Vector<String> &p_html_extensions, bool p_component, HashMap<String, Entry> &r_into, Vector<String> &r_order);
	void _register_components();
	void _unregister_components();

protected:
	static void _bind_methods();

public:
	// Parses the manifest of the mod in p_folder; registers nothing. Null when the folder has no `mod.json`.
	static Ref<HtmlMod> read(const String &p_folder);
	// Registers the mod's components (their scripts only as far as the policy allows).
	void load();

	bool is_valid() const { return valid; }
	String get_id() const { return id; }
	String get_name() const { return name; }
	String get_version() const { return version; }
	String get_folder() const { return folder; }
	Dictionary get_manifest() const { return manifest; }
	HtmlMods::ScriptPolicy get_requested_policy() const { return requested; }
	HtmlMods::ScriptPolicy get_configured_policy() const { return configured; }
	HtmlMods::ScriptPolicy get_policy() const { return policy; }
	PackedStringArray get_messages() const { return messages; }
	PackedStringArray get_page_names() const;
	PackedStringArray get_component_names() const;
	String get_component_tag(const String &p_name) const;
	// The limits of a SANDBOXED mod: true once one was passed and its scripts no longer run.
	bool is_disabled() const;
	String get_disabled_reason() const;
	// Shows page p_page in p_view: the view becomes sandboxed with the mod's folder as its only root, only the mod's components and the
	// game's are expanded in it, the mod's style sheets are added, and the page's script (when the policy allows scripts) is its model.
	Error load_page(HtmlView *p_view, const String &p_page);
	// Unregisters the mod's components and takes back its grants. Views that show it keep what they have until they load another page.
	void unload();
	// Hands the mod's SANDBOXED scripts p_object: a member variable of theirs called p_name holds a stand-in with the methods and
	// signals the object's own script declares (modules/gdscript/gdscript_safe_grants.h). Lasts across load(), until revoke().
	Error grant(const StringName &p_name, Object *p_object);
	void revoke(const StringName &p_name);
	PackedStringArray get_grant_names() const;
	// Components of the game's (or another mod's) that this mod's markup may place.
	void grant_component(const String &p_tag);
	void revoke_component(const String &p_tag);
	PackedStringArray get_granted_components() const;
	// The mod's style sheets, into a view of the game's. A mod without the FULL policy needs the view's sandbox on.
	Error add_style_sheets(HtmlView *p_view);
};
