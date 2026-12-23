/**************************************************************************/
/*  project_index.h                                                       */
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

#include "../style/cow_sharded_map.h"
#include "lang_document.h"

#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

namespace HtmlUI {

// Where a symbol is, in which file.
struct LangSymbolLocation {
	String file;
	LangSymbol symbol;
	int line = 1; // 1-based, for lists and messages; the range is the truth.
	int column = 1;
};

// One distinct name of a kind, for completion lists and the "used in N places" counts.
struct LangNameInfo {
	String name;
	int declarations = 0;
	int usages = 0;
	String detail; // The first declaration's detail: a rule's selector, a custom property's value, a handler's parameters.
	String file; // ... and its file.
};

// An exported variable of a component's script (`@export var max_hp := 3`): the attribute that sets it, `max-hp` (task 636). Read from the
// script's text, so the type is what the script says (`int`, `Array[Item]`, an enum's name) and the default is the initialiser as written.
struct LangComponentExport {
	String attribute; // "max-hp"
	String variable; // "max_hp"
	String type; // "int"; empty when the script's text does not say
	String default_text; // "3"; empty when there is no initialiser
	LangRange name_range; // The variable's name in the script
};

struct LangComponentInfo {
	String tag; // "inventory-slot"
	String html_path;
	String script_path; // "" when the component has none.
	Vector<String> props; // Attributes the script reads from its host (get_attribute("count"), `name == "count"`), then its exported variables as attributes.
	Vector<LangComponentExport> exports; // The script's exported variables (task 636): attributes set them, typed.
	const LangComponentExport *find_export(const String &p_attribute) const {
		const String want = p_attribute.to_lower().replace_char('_', '-');
		for (const LangComponentExport &e : exports) {
			if (e.attribute == want) {
				return &e;
			}
		}
		return nullptr;
	}
	Vector<String> slots; // <slot name="x"> names; "" for the default slot.
	Vector<String> handlers; // The script's funcs: what on:click="" inside the template may name.
	Vector<String> members; // The script's variables, constants and signals: what bind: may read.
};

struct LangEdit {
	String file;
	LangRange range;
	String new_text;
};

struct ProjectIndexConfig {
	// The project setting html_ui/components/folder: every .html under it (recursively) is a component named by its file name.
	String components_folder = "res://components/";
	// Where `res://` is on disk, for an index keyed by absolute paths (the language server: its files are found by their path in the
	// file system, while pages, scenes and scripts write `res://ui/menu.css`). Empty in the editor, whose files are `res://` already.
	String res_root;
};

// The index at one moment: immutable, so any thread may read it while the project index goes on to the next one. Get it from
// ProjectIndex::get_snapshot() and keep it for as long as one operation (a completion, a rename) needs a consistent view.
class ProjectIndexSnapshot : public RefCounted {
	GDCLASS(ProjectIndexSnapshot, RefCounted);

	friend class ProjectIndex;

	ProjectIndexConfig config;
	uint64_t generation = 0;
	HashMap<String, Ref<LangDocument>> documents;
	// Per kind: every declaration and usage of a name. Font families are keyed lower-case (CSS matches them case-insensitively).
	// Sharded and copy on write, so the snapshot of the next change shares every table it does not touch.
	CowShardedMap<String, Vector<LangSymbolLocation>> by_name[SYMBOL_KIND_COUNT];
	StylesheetVariableIndex variables;
	Vector<LangComponentInfo> components;
	// Per page: the scripts the scenes that show it give it (the HtmlView's own, then its scene root's), in the order the scenes sort.
	HashMap<String, Vector<String>> screen_scripts;
	// The words in the scripts' string literals, made when first asked (a snapshot never changes, so it is made once).
	mutable Mutex script_words_lock;
	mutable bool script_words_made = false;
	mutable HashSet<String> script_words;
	mutable Vector<String> script_prefixes; // Words ending in - or _ ("btn-" + kind), and words starting with - ("-active"): a name built at run time.

	static String _key(LangSymbolKind p_kind, const String &p_name);
	static LangSymbolLocation _locate(const Ref<LangDocument> &p_doc, const LangSymbol &p_symbol);
	void _add(const Ref<LangDocument> &p_doc);
	// p_keep_variables: the file's style sheets stay in the variable index, for the add that follows to replace them in place (what
	// lets the index resolve only what an edit changed).
	void _remove(const String &p_path, bool p_keep_variables = false);
	void _finish();
	bool _component_tag_for(const String &p_path, String &r_tag) const;
	Vector<String> _candidate_scripts(const String &p_html_path) const;
	void _remove_from_buckets(const String &p_path, const Vector<LangSymbol> &p_symbols, const String &p_component_tag);

protected:
	static void _bind_methods() {}

public:
	// ---- Files ----
	uint64_t get_generation() const { return generation; } // Grows with every change of the index.
	int get_document_count() const { return documents.size(); }
	Vector<String> get_paths() const; // Sorted.
	Ref<LangDocument> get_document(const String &p_path) const;
	bool has_document(const String &p_path) const { return documents.has(resolve_res(p_path)); }
	// A `res://` path as the index keys it (under config.res_root); any other path as it is.
	String resolve_res(const String &p_path) const {
		return !config.res_root.is_empty() && p_path.begins_with("res://") ? config.res_root.path_join(p_path.substr(6)) : p_path;
	}
	const ProjectIndexConfig &get_config() const { return config; }

	// ---- Symbols ----
	// Where a name is declared and used. A class is declared by a CSS selector and used by class attributes; see LangSymbolKind.
	Vector<LangSymbolLocation> find_declarations(LangSymbolKind p_kind, const String &p_name) const;
	Vector<LangSymbolLocation> find_usages(LangSymbolKind p_kind, const String &p_name) const;
	Vector<LangSymbolLocation> find_all(LangSymbolKind p_kind, const String &p_name) const;
	bool is_declared(LangSymbolKind p_kind, const String &p_name) const;
	// Every distinct name of a kind, sorted. p_prefix: only the names that start with it (case-insensitive).
	Vector<LangNameInfo> get_names(LangSymbolKind p_kind, const String &p_prefix = String()) const;
	// The usages in one file that have no declaration anywhere in the project: an unknown class in class="", a var(--x) nobody
	// declares, an on:click handler no script has, a component tag with no components/<tag>.html. It is what the Problems feature
	// reports; a class a script adds at run time is a false positive, which is why the severity is the feature's to choose.
	Vector<LangSymbol> get_unresolved_usages(const String &p_path) const;
	// Whether a name has a declaration, or a usage, in a file other than p_exclude_path: the problems feature checks an open buffer
	// against the rest of the project, whose copy of that file is older than the text being typed.
	bool is_declared_outside(LangSymbolKind p_kind, const String &p_name, const String &p_exclude_path) const;
	bool is_used_outside(LangSymbolKind p_kind, const String &p_name, const String &p_exclude_path) const;
	// Whether a word appears inside a string literal of any script of the project (`add_class("active")`, `query_selector(".card")`,
	// `set_custom_property("--accent", ...)`): the name may be set at run time, so it is neither unused nor unknown.
	// Whether any file declares anything of the kind (a project with no CSS rule at all has no class to be unknown).
	bool has_any_declaration(LangSymbolKind p_kind) const;
	// Whether a script's string literal holds the word, or looks like the start or end of it (`"btn-" + kind` names btn-primary).
	bool is_named_by_script(const String &p_word) const;

	// ---- Components and handlers ----
	const Vector<LangComponentInfo> &get_components() const { return components; }
	const LangComponentInfo *find_component(const String &p_tag) const;
	// The scripts of the scenes that show a page, as HtmlView finds handlers and bind: paths in them (the HtmlView's own script, then
	// its scene root's); empty when no scene of the project shows it, as for a component.
	Vector<String> get_screen_scripts(const String &p_html_path) const;
	// The script a page's handlers and variables live in: a component's own script, else the first script of a scene that shows the
	// page; empty when the index knows none (task 316).
	String get_own_script(const String &p_html_path) const;
	// Handlers a page may name: the funcs of its component's script first (when the file is a component), then those of the scripts of
	// the scenes that show it, then every func of every script in the project (a page can be loaded from code, so the rest is offered too).
	Vector<LangSymbolLocation> get_handler_candidates(const String &p_html_path) const;
	// Variables, constants and signals a bind: path may start with: the component's script first, then the scenes' scripts, then every script's.
	Vector<LangSymbolLocation> get_member_candidates(const String &p_html_path) const;

	// ---- Custom properties ----
	// 261's index over every style sheet of the project, with var() chains resolved: what colour pickers and a Theme read.
	const StylesheetVariableIndex &get_variable_index() const { return variables; }

	// ---- Rename ----
	// Whether p_new_name is a valid name for the kind (a custom property needs its "--", names have no white space or quotes).
	static bool is_valid_name(LangSymbolKind p_kind, const String &p_new_name, String *r_error = nullptr);
	// The edits that rename every declaration and usage the index knows to p_new_name, grouped by file, last offset first in each
	// file (so they apply in order). Empty with r_error set when the rename is refused; components and paths are not renamed here
	// (a component is its file's name).
	Vector<LangEdit> get_rename_edits(LangSymbolKind p_kind, const String &p_old_name, const String &p_new_name, String *r_error = nullptr) const;
};

// The project's index: documents analysed on whatever thread asks, a new immutable snapshot after each change. Updating is
// incremental: a change to one file analyses that file and patches the previous snapshot's tables (every other document is
// shared, not copied). Thread safe: any thread may update and read; updates are applied one at a time.
class ProjectIndex : public RefCounted {
	GDCLASS(ProjectIndex, RefCounted);

	Mutex write_lock; // One update at a time.
	mutable Mutex pointer_lock; // Guards `current`.
	Ref<ProjectIndexSnapshot> current;

	void _apply(const Vector<Ref<LangDocument>> &p_add, const Vector<String> &p_remove, const ProjectIndexConfig *p_config);

protected:
	static void _bind_methods() {}

public:
	static bool is_indexed_path(const String &p_path); // .html, .htm, .css, .gd, .gdb

	// The snapshot to read: never null, stays valid and unchanged for as long as it is held.
	Ref<ProjectIndexSnapshot> get_snapshot() const;
	uint64_t get_generation() const;

	// Changes the components folder (re-reads nothing: every document is kept, the component table is rebuilt).
	void set_config(const ProjectIndexConfig &p_config);

	// One file changed or is new: analyses p_text and replaces the file's document. Returns the new document.
	Ref<LangDocument> update_file(const String &p_path, const String &p_text, uint64_t p_version = 0);
	// Reads the file from disk (FileAccess) and does the same; removes the file when it cannot be read.
	Ref<LangDocument> update_file_from_disk(const String &p_path, uint64_t p_version = 0);
	// Many at once: one new snapshot for all of them (a first scan, a git checkout).
	void update_documents(const Vector<Ref<LangDocument>> &p_documents);
	void remove_file(const String &p_path);
	void remove_files(const Vector<String> &p_paths);
	// A file renamed or moved: its text is analysed again under the new path (a component's name and a variable's file come from
	// the path).
	Ref<LangDocument> rename_file(const String &p_old_path, const String &p_new_path, const String &p_text);
	void clear();

	ProjectIndex();
};

} // namespace HtmlUI
