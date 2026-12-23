/**************************************************************************/
/*  project_index.cpp                                                     */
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

#include "project_index.h"

#include "../view/html_component.h"
#include "lang_script.h"
#include "lang_script_refs.h"

#include "core/io/file_access.h"
#include "core/templates/hash_set.h"

namespace HtmlUI {

namespace {

// A family written bare is a run of identifiers: a space, a digit first or any other character needs quotes.
bool font_name_needs_quotes(const String &p_name) {
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		const bool ident = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-' || c > 127 || (c >= '0' && c <= '9' && i > 0 && p_name[i - 1] != ' ');
		if (!ident) {
			return true;
		}
	}
	return false;
}

} // namespace

// ---- ProjectIndexSnapshot ----

String ProjectIndexSnapshot::_key(LangSymbolKind p_kind, const String &p_name) {
	return (p_kind == SYMBOL_FONT_FAMILY || p_kind == SYMBOL_COMPONENT) ? p_name.to_lower() : p_name;
}

LangSymbolLocation ProjectIndexSnapshot::_locate(const Ref<LangDocument> &p_doc, const LangSymbol &p_symbol) {
	LangSymbolLocation loc;
	loc.file = p_doc->get_path();
	loc.symbol = p_symbol;
	const LangPosition pos = p_doc->get_lines().position_at(p_symbol.range.begin);
	loc.line = pos.line + 1;
	loc.column = pos.column + 1;
	return loc;
}

bool ProjectIndexSnapshot::_component_tag_for(const String &p_path, String &r_tag) const {
	if (LangDocument::file_kind_for_path(p_path) != FILE_HTML || config.components_folder.is_empty()) {
		return false;
	}
	String folder = config.components_folder;
	if (!folder.ends_with("/")) {
		folder += "/";
	}
	if (!p_path.begins_with(folder)) {
		return false;
	}
	const String tag = p_path.get_file().get_basename().to_lower();
	if (!ComponentRegistry::is_valid_tag(tag)) {
		return false;
	}
	r_tag = tag;
	return true;
}

void ProjectIndexSnapshot::_add(const Ref<LangDocument> &p_doc) {
	const String &path = p_doc->get_path();
	documents[path] = p_doc;
	for (const LangSymbol &s : p_doc->get_symbols()) {
		by_name[s.kind].get_or_add(_key(s.kind, s.name)).push_back(_locate(p_doc, s));
	}
	String tag;
	if (_component_tag_for(path, tag)) {
		// The file is the declaration of its tag.
		LangSymbol s;
		s.kind = SYMBOL_COMPONENT;
		s.role = ROLE_DECLARATION;
		s.site = SITE_FILE;
		s.name = tag;
		s.range = LangRange(0, 0);
		s.context = LangRange(0, p_doc->get_text().length());
		s.detail = path;
		LangSymbolLocation loc;
		loc.file = path;
		loc.symbol = s;
		by_name[SYMBOL_COMPONENT].get_or_add(tag).push_back(loc);
	}
	if (p_doc->get_file_kind() == FILE_HTML || p_doc->get_file_kind() == FILE_CSS) {
		variables.set_file(p_doc->get_variables());
	}
}

void ProjectIndexSnapshot::_remove_from_buckets(const String &p_path, const Vector<LangSymbol> &p_symbols, const String &p_component_tag) {
	HashSet<String> touched[SYMBOL_KIND_COUNT];
	for (const LangSymbol &s : p_symbols) {
		touched[s.kind].insert(_key(s.kind, s.name));
	}
	if (!p_component_tag.is_empty()) {
		touched[SYMBOL_COMPONENT].insert(p_component_tag);
	}
	for (int k = 0; k < SYMBOL_KIND_COUNT; k++) {
		for (const String &key : touched[k]) {
			Vector<LangSymbolLocation> *locations = by_name[k].getptr_for_write(key);
			if (!locations) {
				continue;
			}
			Vector<LangSymbolLocation> kept;
			for (const LangSymbolLocation &loc : *locations) {
				if (loc.file != p_path) {
					kept.push_back(loc);
				}
			}
			if (kept.is_empty()) {
				by_name[k].erase(key);
			} else {
				*locations = kept;
			}
		}
	}
}

void ProjectIndexSnapshot::_remove(const String &p_path, bool p_keep_variables) {
	HashMap<String, Ref<LangDocument>>::Iterator it = documents.find(p_path);
	if (!it) {
		return;
	}
	const Ref<LangDocument> doc = it->value;
	String tag;
	if (!_component_tag_for(p_path, tag)) {
		tag = String();
	}
	_remove_from_buckets(p_path, doc->get_symbols(), tag);
	if (!p_keep_variables && (doc->get_file_kind() == FILE_HTML || doc->get_file_kind() == FILE_CSS)) {
		variables.remove_file(p_path);
	}
	documents.remove(it);
}

void ProjectIndexSnapshot::_finish() {
	variables.resolve();
	screen_scripts.clear();
	for (const String &path : get_paths()) {
		const Ref<LangDocument> scene = documents[path];
		if (scene->get_file_kind() != FILE_SCENE) {
			continue;
		}
		for (const LangSceneScreen &screen : scene->get_screens()) {
			Vector<String> &scripts = screen_scripts[screen.html_path];
			for (const String &script : { screen.view_script, screen.owner_script }) {
				if (!script.is_empty() && !scripts.has(script)) {
					scripts.push_back(script);
				}
			}
		}
	}
	components.clear();
	// A component is a .html under the folder; its script is the .gd (else .gdb) beside it with the same name.
	Vector<String> paths = get_paths();
	for (const String &path : paths) {
		String tag;
		if (!_component_tag_for(path, tag)) {
			continue;
		}
		const Ref<LangDocument> html = documents[path];
		LangComponentInfo info;
		info.tag = tag;
		info.html_path = path;
		const String base = path.get_basename();
		if (documents.has(base + ".gd")) {
			info.script_path = base + ".gd";
		} else if (documents.has(base + ".gdb")) {
			info.script_path = base + ".gdb";
		}
		for (const LangSymbol &s : html->get_symbols()) {
			if (s.kind == SYMBOL_SLOT && s.role == ROLE_DECLARATION) {
				info.slots.push_back(s.name);
			}
		}
		// <slot> with no name is the default slot: the symbol exists only for a named one.
		if (html->get_tree().find_element_by_tag("slot") >= 0) {
			bool has_default = false;
			Vector<int> elements;
			html->get_tree().get_elements(elements);
			for (int e : elements) {
				const HtmlSourceNode &n = html->get_tree().get(e);
				if (n.tag == "slot" && !n.find_attribute("name")) {
					has_default = true;
				}
			}
			if (has_default) {
				info.slots.insert(0, String());
			}
		}
		if (!info.script_path.is_empty()) {
			const Ref<LangDocument> script = documents[info.script_path];
			info.props = script->get_script_info().attribute_reads;
			for (const LangScriptItem &item : script->get_script_info().items) {
				if (item.kind == LangScriptItem::VAR && item.is_exported && !item.is_static) {
					LangComponentExport exported;
					exported.variable = item.name;
					exported.attribute = item.name.to_snake_case().replace_char('_', '-');
					exported.type = item.type.begins_with("const:") ? item.type.substr(6) : item.type; // `Color.WHITE` is a Color
					exported.name_range = item.name_range;
					const int eq = item.detail.find("=");
					if (eq >= 0) {
						exported.default_text = item.detail.substr(eq + 1).strip_edges();
					}
					info.exports.push_back(exported);
					if (!info.props.has(exported.attribute)) {
						info.props.push_back(exported.attribute);
					}
				}
				if (item.kind == LangScriptItem::FUNC) {
					info.handlers.push_back(item.name);
				} else {
					info.members.push_back(item.name);
				}
			}
		}
		components.push_back(info);
	}
}

Vector<String> ProjectIndexSnapshot::get_paths() const {
	Vector<String> paths;
	for (const KeyValue<String, Ref<LangDocument>> &kv : documents) {
		paths.push_back(kv.key);
	}
	paths.sort();
	return paths;
}

Ref<LangDocument> ProjectIndexSnapshot::get_document(const String &p_path) const {
	HashMap<String, Ref<LangDocument>>::ConstIterator it = documents.find(resolve_res(p_path));
	return it ? it->value : Ref<LangDocument>();
}

Vector<LangSymbolLocation> ProjectIndexSnapshot::find_all(LangSymbolKind p_kind, const String &p_name) const {
	const Vector<LangSymbolLocation> *locations = by_name[p_kind].getptr(_key(p_kind, p_name));
	return locations ? *locations : Vector<LangSymbolLocation>();
}

Vector<LangSymbolLocation> ProjectIndexSnapshot::find_declarations(LangSymbolKind p_kind, const String &p_name) const {
	Vector<LangSymbolLocation> out;
	for (const LangSymbolLocation &loc : find_all(p_kind, p_name)) {
		if (loc.symbol.role == ROLE_DECLARATION) {
			out.push_back(loc);
		}
	}
	return out;
}

Vector<LangSymbolLocation> ProjectIndexSnapshot::find_usages(LangSymbolKind p_kind, const String &p_name) const {
	Vector<LangSymbolLocation> out;
	for (const LangSymbolLocation &loc : find_all(p_kind, p_name)) {
		if (loc.symbol.role == ROLE_USAGE) {
			out.push_back(loc);
		}
	}
	return out;
}

bool ProjectIndexSnapshot::is_declared(LangSymbolKind p_kind, const String &p_name) const {
	const Vector<LangSymbolLocation> *locations = by_name[p_kind].getptr(_key(p_kind, p_name));
	if (!locations) {
		return false;
	}
	for (const LangSymbolLocation &loc : *locations) {
		if (loc.symbol.role == ROLE_DECLARATION) {
			return true;
		}
	}
	return false;
}

Vector<LangNameInfo> ProjectIndexSnapshot::get_names(LangSymbolKind p_kind, const String &p_prefix) const {
	Vector<LangNameInfo> out;
	const String prefix = p_prefix.to_lower();
	by_name[p_kind].for_each([&](const String &p_key, const Vector<LangSymbolLocation> &p_locations) {
		if (!prefix.is_empty() && !p_key.to_lower().begins_with(prefix)) {
			return;
		}
		LangNameInfo info;
		info.name = p_key;
		bool have_detail = false;
		for (const LangSymbolLocation &loc : p_locations) {
			if (loc.symbol.role == ROLE_DECLARATION) {
				info.declarations++;
				if (!have_detail) {
					// The name as the declaration wrote it (a font family keeps its case).
					info.name = loc.symbol.name;
					info.detail = loc.symbol.detail;
					info.file = loc.file;
					have_detail = true;
				}
			} else {
				info.usages++;
			}
		}
		if (!have_detail && !p_locations.is_empty()) {
			info.name = p_locations[0].symbol.name;
		}
		out.push_back(info);
	});
	struct NameLess {
		bool operator()(const LangNameInfo &a, const LangNameInfo &b) const { return a.name < b.name; }
	};
	out.sort_custom<NameLess>();
	return out;
}

Vector<LangSymbol> ProjectIndexSnapshot::get_unresolved_usages(const String &p_path) const {
	Vector<LangSymbol> out;
	const Ref<LangDocument> doc = get_document(p_path);
	if (doc.is_null()) {
		return out;
	}
	for (const LangSymbol &s : doc->get_symbols()) {
		if (s.role != ROLE_USAGE) {
			continue;
		}
		switch (s.kind) {
			case SYMBOL_CLASS:
			case SYMBOL_ID:
			case SYMBOL_CUSTOM_PROPERTY:
			case SYMBOL_KEYFRAMES:
			case SYMBOL_HANDLER:
			case SYMBOL_SLOT:
				break;
			case SYMBOL_COMPONENT:
				break;
			default:
				continue;
		}
		if (!is_declared(s.kind, s.name)) {
			out.push_back(s);
		}
	}
	return out;
}

static bool has_symbol_outside(const CowShardedMap<String, Vector<LangSymbolLocation>> &p_map, const String &p_key, LangSymbolRole p_role, const String &p_exclude_path) {
	const Vector<LangSymbolLocation> *locations = p_map.getptr(p_key);
	if (!locations) {
		return false;
	}
	for (const LangSymbolLocation &loc : *locations) {
		if (loc.symbol.role == p_role && loc.file != p_exclude_path) {
			return true;
		}
	}
	return false;
}

bool ProjectIndexSnapshot::is_declared_outside(LangSymbolKind p_kind, const String &p_name, const String &p_exclude_path) const {
	return has_symbol_outside(by_name[p_kind], _key(p_kind, p_name), ROLE_DECLARATION, p_exclude_path);
}

bool ProjectIndexSnapshot::is_used_outside(LangSymbolKind p_kind, const String &p_name, const String &p_exclude_path) const {
	return has_symbol_outside(by_name[p_kind], _key(p_kind, p_name), ROLE_USAGE, p_exclude_path);
}

bool ProjectIndexSnapshot::has_any_declaration(LangSymbolKind p_kind) const {
	bool found = false;
	by_name[p_kind].for_each([&](const String &, const Vector<LangSymbolLocation> &p_locations) {
		if (found) {
			return;
		}
		for (const LangSymbolLocation &loc : p_locations) {
			if (loc.symbol.role == ROLE_DECLARATION) {
				found = true;
				return;
			}
		}
	});
	return found;
}

bool ProjectIndexSnapshot::is_named_by_script(const String &p_word) const {
	MutexLock lock(script_words_lock);
	if (!script_words_made) {
		const auto add_word = [&](const String &w) {
			script_words.insert(w);
			if (w.length() >= 2 && !w.begins_with("--") && (w.ends_with("-") || w.ends_with("_") || (w.begins_with("-") && w.length() >= 3))) {
				script_prefixes.push_back(w);
			}
		};
		for (const KeyValue<String, Ref<LangDocument>> &kv : documents) {
			const Ref<LangDocument> &d = kv.value;
			Vector<String> words;
			if (d->get_file_kind() == FILE_SCRIPT) {
				words = d->get_script_info().string_words;
			} else if (d->get_file_kind() == FILE_SCENE) {
				// A scene's string values (a class set on a node, an override link) name things at run time too.
				// The [headers] are left out: node names and types are not what a page's rules style.
				String values;
				for (const String &line : d->get_text().split("\n")) {
					if (!line.begins_with("[")) {
						values += line + "\n";
					}
				}
				lang_scan_string_words(values, words);
			} else if (d->get_file_kind() == FILE_HTML) {
				// The code of a <script> element is not read further, but its strings say what it names.
				for (const LangRegion &r : d->get_regions()) {
					if (r.kind == REGION_SCRIPT && r.range.is_valid()) {
						lang_scan_string_words(d->get_text().substr(r.range.begin, r.range.length()), words);
					}
				}
			}
			for (const String &w : words) {
				add_word(w);
			}
		}
		script_words_made = true;
	}
	if (script_words.has(p_word)) {
		return true;
	}
	for (const String &w : script_prefixes) {
		if (p_word.length() > w.length() && (w.begins_with("-") ? p_word.ends_with(w) : p_word.begins_with(w))) {
			return true;
		}
	}
	return false;
}

const LangComponentInfo *ProjectIndexSnapshot::find_component(const String &p_tag) const {
	const String tag = p_tag.to_lower();
	for (const LangComponentInfo &c : components) {
		if (c.tag == tag) {
			return &c;
		}
	}
	return nullptr;
}

static void append_script_items(const Ref<LangDocument> &p_doc, bool p_funcs, Vector<LangSymbolLocation> &r_out, HashSet<String> &r_seen) {
	for (const LangSymbol &s : p_doc->get_symbols()) {
		const bool is_func = s.kind == SYMBOL_HANDLER;
		if (s.role != ROLE_DECLARATION || (s.kind != SYMBOL_HANDLER && s.kind != SYMBOL_MEMBER) || is_func != p_funcs) {
			continue;
		}
		const String key = p_doc->get_path() + ":" + s.name;
		if (r_seen.has(key)) {
			continue;
		}
		r_seen.insert(key);
		LangSymbolLocation loc;
		loc.file = p_doc->get_path();
		loc.symbol = s;
		const LangPosition pos = p_doc->get_lines().position_at(s.range.begin);
		loc.line = pos.line + 1;
		loc.column = pos.column + 1;
		r_out.push_back(loc);
	}
}

Vector<String> ProjectIndexSnapshot::get_screen_scripts(const String &p_html_path) const {
	HashMap<String, Vector<String>>::ConstIterator it = screen_scripts.find(p_html_path);
	return it ? it->value : Vector<String>();
}

String ProjectIndexSnapshot::get_own_script(const String &p_html_path) const {
	String tag;
	if (_component_tag_for(p_html_path, tag)) {
		if (const LangComponentInfo *c = find_component(tag)) {
			HashMap<String, Ref<LangDocument>>::ConstIterator doc = documents.find(c->script_path);
			if (doc && doc->value->get_file_kind() == FILE_SCRIPT) {
				return c->script_path;
			}
		}
	}
	for (const String &path : get_screen_scripts(p_html_path)) {
		HashMap<String, Ref<LangDocument>>::ConstIterator doc = documents.find(path);
		if (doc && doc->value->get_file_kind() == FILE_SCRIPT) {
			return path;
		}
	}
	return String();
}

// The scripts to read candidates from, in the order they are offered: a component's own, a screen's, then every other.
Vector<String> ProjectIndexSnapshot::_candidate_scripts(const String &p_html_path) const {
	Vector<String> ordered;
	HashSet<String> seen;
	auto add = [&](const String &p_path) {
		if (p_path.is_empty() || seen.has(p_path)) {
			return;
		}
		HashMap<String, Ref<LangDocument>>::ConstIterator doc = documents.find(p_path);
		if (!doc || doc->value->get_file_kind() != FILE_SCRIPT) {
			return;
		}
		seen.insert(p_path);
		ordered.push_back(p_path);
	};
	String tag;
	if (_component_tag_for(p_html_path, tag)) {
		if (const LangComponentInfo *c = find_component(tag)) {
			add(c->script_path);
		}
	}
	for (const String &path : get_screen_scripts(p_html_path)) {
		add(path);
	}
	for (const String &path : get_paths()) {
		add(path);
	}
	return ordered;
}

Vector<LangSymbolLocation> ProjectIndexSnapshot::get_handler_candidates(const String &p_html_path) const {
	Vector<LangSymbolLocation> out;
	HashSet<String> seen;
	for (const String &path : _candidate_scripts(p_html_path)) {
		append_script_items(documents[path], true, out, seen);
	}
	return out;
}

Vector<LangSymbolLocation> ProjectIndexSnapshot::get_member_candidates(const String &p_html_path) const {
	Vector<LangSymbolLocation> out;
	HashSet<String> seen;
	for (const String &path : _candidate_scripts(p_html_path)) {
		append_script_items(documents[path], false, out, seen);
	}
	return out;
}

bool ProjectIndexSnapshot::is_valid_name(LangSymbolKind p_kind, const String &p_new_name, String *r_error) {
	auto fail = [&](const String &p_message) {
		if (r_error) {
			*r_error = p_message;
		}
		return false;
	};
	if (p_new_name.is_empty()) {
		return fail("The name is empty.");
	}
	// A font family is a name of words: Open Sans. Every other kind is one word.
	const bool words = p_kind == SYMBOL_FONT_FAMILY;
	for (int i = 0; i < p_new_name.length(); i++) {
		const char32_t c = p_new_name[i];
		if ((c == ' ' && !words) || c == '\t' || c == '\n' || c == '\r' || c == '"' || c == '\'' || c == '{' || c == '}' || c == ';' || c == ':' || c == ',' || c == '(' || c == ')' || c == '<' || c == '>' || c == '=' || c == '/' || c == '\\') {
			return fail(vformat("A name cannot contain '%s'.", String::chr(c)));
		}
	}
	if (words && (p_new_name.begins_with(" ") || p_new_name.ends_with(" ") || p_new_name.contains("  "))) {
		return fail("A font family has single spaces between its words and none at either end.");
	}
	switch (p_kind) {
		case SYMBOL_CUSTOM_PROPERTY:
			if (!p_new_name.begins_with("--") || p_new_name.length() <= 2) {
				return fail("A custom property starts with `--`.");
			}
			break;
		case SYMBOL_CLASS:
		case SYMBOL_ID:
		case SYMBOL_KEYFRAMES:
		case SYMBOL_SLOT:
			if (p_new_name.begins_with(".") || p_new_name.begins_with("#") || (p_new_name[0] >= '0' && p_new_name[0] <= '9' && p_kind != SYMBOL_ID)) {
				return fail("A name does not start with `.`, `#` or a digit.");
			}
			break;
		case SYMBOL_HANDLER:
		case SYMBOL_MODEL:
		case SYMBOL_MEMBER: {
			const char32_t c = p_new_name[0];
			if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_')) {
				return fail("A script name starts with a letter or `_`.");
			}
			for (int i = 0; i < p_new_name.length(); i++) {
				const char32_t d = p_new_name[i];
				if (!((d >= 'a' && d <= 'z') || (d >= 'A' && d <= 'Z') || d == '_' || (d >= '0' && d <= '9'))) {
					return fail("A script name has letters, digits and `_` only.");
				}
			}
		} break;
		case SYMBOL_COMPONENT:
			if (!ComponentRegistry::is_valid_tag(p_new_name)) {
				return fail("A component tag has lower-case letters, digits, `-`, `_` or `.`, a hyphen in it and a letter first.");
			}
			break;
		case SYMBOL_FONT_FAMILY:
			break;
		case SYMBOL_PATH:
			return fail("A path is renamed by moving the file.");
		default:
			break;
	}
	return true;
}

Vector<LangEdit> ProjectIndexSnapshot::get_rename_edits(LangSymbolKind p_kind, const String &p_old_name, const String &p_new_name, String *r_error) const {
	Vector<LangEdit> edits;
	const LangSymbolKind kind = p_kind == SYMBOL_MODEL ? SYMBOL_MEMBER : p_kind; // A page's {{ name }} reads the script's variable.
	if (!is_valid_name(kind, p_new_name, r_error)) {
		return edits;
	}
	Vector<LangSymbolLocation> locations = find_all(kind, p_old_name);
	if (kind == SYMBOL_MEMBER) {
		locations.append_array(find_all(SYMBOL_MODEL, p_old_name));
	}
	HashSet<String> seen; // file:begin, so a place found twice is edited once.
	HashSet<String> scripts; // The scripts that declare the name: their own uses change too.
	for (const LangSymbolLocation &loc : locations) {
		if (loc.symbol.site == SITE_FILE || !loc.symbol.range.is_valid() || loc.symbol.range.length() == 0) {
			continue;
		}
		LangEdit edit;
		edit.file = loc.file;
		edit.range = loc.symbol.range;
		edit.new_text = p_new_name;
		if (kind == SYMBOL_FONT_FAMILY && font_name_needs_quotes(p_new_name)) {
			// Several words need quotes where the family was written bare (font-family: Fancy, serif). Single quotes, which sit inside
			// a style attribute and a script's string alike.
			const Ref<LangDocument> doc = get_document(loc.file);
			if (doc.is_valid()) {
				const String &text = doc->get_text();
				const int before = loc.symbol.range.begin - 1;
				const bool quoted = before >= 0 && (text[before] == '"' || text[before] == '\'');
				if (!quoted) {
					edit.new_text = "'" + p_new_name + "'";
				}
			}
		}
		if (seen.has(vformat("%s:%d", loc.file, loc.symbol.range.begin))) {
			continue;
		}
		seen.insert(vformat("%s:%d", loc.file, loc.symbol.range.begin));
		edits.push_back(edit);
		if ((kind == SYMBOL_HANDLER || kind == SYMBOL_MEMBER) && loc.symbol.role == ROLE_DECLARATION && loc.symbol.site == SITE_SCRIPT) {
			scripts.insert(loc.file);
		}
	}
	for (const String &file : scripts) {
		const Ref<LangDocument> doc = get_document(file);
		if (doc.is_null()) {
			continue;
		}
		for (const LangRange &use : lang_find_script_name_uses(doc->get_text(), p_old_name)) {
			if (seen.has(vformat("%s:%d", file, use.begin))) {
				continue;
			}
			seen.insert(vformat("%s:%d", file, use.begin));
			LangEdit edit;
			edit.file = file;
			edit.range = use;
			edit.new_text = p_new_name;
			edits.push_back(edit);
		}
	}
	// Per file, the last offset first, so applying them in the order given never moves one still to come.
	struct EditLess {
		bool operator()(const LangEdit &a, const LangEdit &b) const {
			if (a.file != b.file) {
				return a.file < b.file;
			}
			return a.range.begin > b.range.begin;
		}
	};
	edits.sort_custom<EditLess>();
	return edits;
}

// ---- ProjectIndex ----

ProjectIndex::ProjectIndex() {
	current.instantiate();
}

bool ProjectIndex::is_indexed_path(const String &p_path) {
	return LangDocument::file_kind_for_path(p_path) != FILE_UNKNOWN;
}

Ref<ProjectIndexSnapshot> ProjectIndex::get_snapshot() const {
	MutexLock lock(pointer_lock);
	return current;
}

uint64_t ProjectIndex::get_generation() const {
	MutexLock lock(pointer_lock);
	return current->get_generation();
}

void ProjectIndex::_apply(const Vector<Ref<LangDocument>> &p_add, const Vector<String> &p_remove, const ProjectIndexConfig *p_config) {
	MutexLock write(write_lock);
	Ref<ProjectIndexSnapshot> previous = get_snapshot();
	Ref<ProjectIndexSnapshot> next;
	next.instantiate();
	next->config = p_config ? *p_config : previous->config;
	next->generation = previous->generation + 1;
	next->documents = previous->documents;
	for (int k = 0; k < SYMBOL_KIND_COUNT; k++) {
		next->by_name[k] = previous->by_name[k];
	}
	next->variables = previous->variables;
	if (p_config && (p_config->components_folder != previous->config.components_folder || p_config->res_root != previous->config.res_root)) {
		// A component's declaration comes from where its file is: every document is added again under the new folder.
		Vector<Ref<LangDocument>> all;
		for (const KeyValue<String, Ref<LangDocument>> &kv : previous->documents) {
			all.push_back(kv.value);
		}
		next->documents.clear();
		for (int k = 0; k < SYMBOL_KIND_COUNT; k++) {
			next->by_name[k].clear();
		}
		next->variables.clear();
		for (const Ref<LangDocument> &d : all) {
			next->_add(d);
		}
	}
	for (const String &path : p_remove) {
		next->_remove(path);
	}
	for (const Ref<LangDocument> &d : p_add) {
		// The same file again (an edit): its style sheets are replaced in place, not removed and added.
		const bool has_sheets = d->get_file_kind() == FILE_HTML || d->get_file_kind() == FILE_CSS;
		next->_remove(d->get_path(), has_sheets);
		next->_add(d);
	}
	next->_finish();
	MutexLock pointer(pointer_lock);
	current = next;
}

Ref<LangDocument> ProjectIndex::update_file(const String &p_path, const String &p_text, uint64_t p_version) {
	Ref<LangDocument> doc = LangDocument::analyse(p_path, p_text, p_version);
	Vector<Ref<LangDocument>> add;
	add.push_back(doc);
	_apply(add, Vector<String>(), nullptr);
	return doc;
}

Ref<LangDocument> ProjectIndex::update_file_from_disk(const String &p_path, uint64_t p_version) {
	Error err = OK;
	const String text = FileAccess::get_file_as_string(p_path, &err);
	if (err != OK) {
		remove_file(p_path);
		return Ref<LangDocument>();
	}
	return update_file(p_path, text, p_version);
}

void ProjectIndex::update_documents(const Vector<Ref<LangDocument>> &p_documents) {
	_apply(p_documents, Vector<String>(), nullptr);
}

void ProjectIndex::remove_file(const String &p_path) {
	Vector<String> remove;
	remove.push_back(p_path);
	_apply(Vector<Ref<LangDocument>>(), remove, nullptr);
}

void ProjectIndex::remove_files(const Vector<String> &p_paths) {
	_apply(Vector<Ref<LangDocument>>(), p_paths, nullptr);
}

Ref<LangDocument> ProjectIndex::rename_file(const String &p_old_path, const String &p_new_path, const String &p_text) {
	Ref<LangDocument> doc = LangDocument::analyse(p_new_path, p_text);
	Vector<Ref<LangDocument>> add;
	add.push_back(doc);
	Vector<String> remove;
	remove.push_back(p_old_path);
	_apply(add, remove, nullptr);
	return doc;
}

void ProjectIndex::set_config(const ProjectIndexConfig &p_config) {
	_apply(Vector<Ref<LangDocument>>(), Vector<String>(), &p_config);
}

void ProjectIndex::clear() {
	MutexLock write(write_lock);
	Ref<ProjectIndexSnapshot> previous = get_snapshot();
	Ref<ProjectIndexSnapshot> next;
	next.instantiate();
	next->config = previous->config;
	next->generation = previous->generation + 1;
	MutexLock pointer(pointer_lock);
	current = next;
}

} // namespace HtmlUI
