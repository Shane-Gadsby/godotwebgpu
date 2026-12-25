/**************************************************************************/
/*  html_component.cpp                                                    */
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

#include "html_component.h"

#include "html_document.h"
#include "html_element.h"
#include "html_mods_sandbox.h"
#include "html_parser_decl.h"
#include "html_view.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"

using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// HtmlComponent

void HtmlComponent::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_host", "host"), &HtmlComponent::set_host);
	ClassDB::bind_method(D_METHOD("get_host"), &HtmlComponent::get_host);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "host", PROPERTY_HINT_RESOURCE_TYPE, "HtmlElement", PROPERTY_USAGE_NONE), "set_host", "get_host");

	GDVIRTUAL_BIND(_ready, "host");
	GDVIRTUAL_BIND(_attribute_changed, "name", "old_value", "new_value");
	GDVIRTUAL_BIND(_removed);
}

// ---------------------------------------------------------------------------------------------------------------------
// Registry

static const int MAX_SCAN_DEPTH = 6;

struct RegistryEntry {
	ComponentDefinition def;
	bool automatic = false;
};

static HashMap<StringName, RegistryEntry> &entries() {
	static HashMap<StringName, RegistryEntry> e;
	return e;
}

bool ComponentRegistry::scanned = false;
uint32_t ComponentRegistry::next_version = 1;

bool ComponentRegistry::is_valid_tag(const String &p_tag) {
	// HTML "valid custom element name": starts with a lower-case letter, contains a hyphen, no upper-case letters. The names
	// the HTML spec reserves (they are SVG/MathML elements) and our own <godot-slot> are refused too.
	if (p_tag.length() < 3 || !p_tag.contains_char('-') || p_tag[0] < 'a' || p_tag[0] > 'z') {
		return false;
	}
	for (int i = 0; i < p_tag.length(); i++) {
		const char32_t c = p_tag[i];
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) {
			return false;
		}
	}
	static const char *reserved[] = { "annotation-xml", "color-profile", "font-face", "font-face-src", "font-face-uri", "font-face-format", "font-face-name", "missing-glyph", "godot-slot" };
	for (const char *r : reserved) {
		if (p_tag == r) {
			return false;
		}
	}
	return true;
}

void ComponentRegistry::register_path(const String &p_tag, const String &p_html_path, const String &p_script_path) {
	const String tag = p_tag.to_lower();
	ERR_FAIL_COND_MSG(!is_valid_tag(tag), vformat("'%s' is not a valid component tag: it needs a hyphen and lower-case letters, digits, '-', '_' or '.'.", p_tag));
	RegistryEntry e;
	e.def.html_path = p_html_path;
	e.def.script_path = p_script_path;
	e.def.version = next_version++;
	entries()[StringName(tag)] = e;
}

HashMap<String, HashSet<StringName>> &ComponentRegistry::_mod_grants() {
	static HashMap<String, HashSet<StringName>> grants;
	return grants;
}

void ComponentRegistry::revoke_from_mod(const String &p_mod, const StringName &p_tag) {
	if (HashSet<StringName> *tags = _mod_grants().getptr(p_mod)) {
		tags->erase(p_tag);
	}
}

bool ComponentRegistry::is_granted_to_mod(const String &p_mod, const StringName &p_tag) {
	const HashSet<StringName> *tags = _mod_grants().getptr(p_mod);
	return tags && tags->has(p_tag);
}

Vector<StringName> ComponentRegistry::get_granted_to_mod(const String &p_mod) {
	Vector<StringName> result;
	if (const HashSet<StringName> *tags = _mod_grants().getptr(p_mod)) {
		for (const StringName &tag : *tags) {
			result.push_back(tag);
		}
	}
	return result;
}

void ComponentRegistry::register_mod(const String &p_tag, const String &p_html_path, const String &p_script_path, const String &p_owner, bool p_confined) {
	const String tag = p_tag.to_lower();
	ERR_FAIL_COND_MSG(!is_valid_tag(tag), vformat("'%s' is not a valid component tag: it needs a hyphen and lower-case letters, digits, '-', '_' or '.'.", p_tag));
	RegistryEntry e;
	e.def.html_path = p_html_path;
	e.def.script_path = p_script_path;
	e.def.no_script = p_script_path.is_empty();
	e.def.owner_mod = p_owner;
	e.def.confined = p_confined;
	e.def.version = next_version++;
	entries()[StringName(tag)] = e;
}

void ComponentRegistry::register_sandboxed_mod(const String &p_tag, const String &p_html_path, const Ref<Script> &p_script, const String &p_owner, const Ref<RefCounted> &p_grants) {
	register_mod(p_tag, p_html_path, String(), p_owner, true);
	RegistryEntry *e = entries().getptr(StringName(p_tag.to_lower()));
	ERR_FAIL_NULL(e);
	e->def.script = p_script;
	e->def.grants = p_grants;
}

void ComponentRegistry::register_source(const String &p_tag, const String &p_html, const Ref<Script> &p_script) {
	const String tag = p_tag.to_lower();
	ERR_FAIL_COND_MSG(!is_valid_tag(tag), vformat("'%s' is not a valid component tag: it needs a hyphen and lower-case letters, digits, '-', '_' or '.'.", p_tag));
	RegistryEntry e;
	e.def.html_source = p_html;
	e.def.from_source = true;
	e.def.script = p_script;
	e.def.version = next_version++;
	entries()[StringName(tag)] = e;
}

void ComponentRegistry::unregister(const String &p_tag) {
	entries().erase(StringName(p_tag.to_lower()));
}

void ComponentRegistry::clear() {
	// Lets go of every definition, and so of the Ref<Script> a registration with a script held. Without it the static map
	// frees them at process exit, after the script languages are gone: a C# script then locks a mutex of a deleted language.
	entries().clear();
	scanned = false;
}

void ComponentRegistry::_scan_folder(const String &p_folder, int p_depth) {
	Ref<DirAccess> dir = DirAccess::open(p_folder);
	if (dir.is_null()) {
		return;
	}
	Vector<String> subfolders;
	dir->list_dir_begin();
	for (String f = dir->get_next(); !f.is_empty(); f = dir->get_next()) {
		if (f.begins_with(".")) {
			continue;
		}
		if (dir->current_is_dir()) {
			subfolders.push_back(f);
		} else if (f.get_extension().to_lower() == "html") {
			const String tag = f.get_basename().to_lower();
			if (!is_valid_tag(tag)) {
				continue;
			}
			HashMap<StringName, RegistryEntry>::Iterator it = entries().find(StringName(tag));
			if (it && !it->value.automatic) {
				continue; // Registered by hand: wins.
			}
			RegistryEntry e;
			e.automatic = true;
			e.def.html_path = p_folder.path_join(f);
			e.def.version = next_version++;
			entries()[StringName(tag)] = e;
		}
	}
	dir->list_dir_end();
	if (p_depth < MAX_SCAN_DEPTH) {
		for (const String &s : subfolders) {
			_scan_folder(p_folder.path_join(s), p_depth + 1);
		}
	}
}

void ComponentRegistry::ensure_scanned() {
	if (scanned) {
		return;
	}
	scanned = true;
	ProjectSettings *ps = ProjectSettings::get_singleton();
	if (!ps || !ps->has_setting("html_ui/components/folder")) {
		return;
	}
	const String folder = ps->get_setting("html_ui/components/folder");
	if (!folder.is_empty()) {
		_scan_folder(folder, 0);
	}
}

void ComponentRegistry::rescan() {
	Vector<StringName> stale;
	for (const KeyValue<StringName, RegistryEntry> &kv : entries()) {
		if (kv.value.automatic) {
			stale.push_back(kv.key);
		}
	}
	for (const StringName &s : stale) {
		entries().erase(s);
	}
	scanned = false;
	ensure_scanned();
}

bool ComponentRegistry::is_empty() {
	ensure_scanned();
	return entries().is_empty();
}

const ComponentDefinition *ComponentRegistry::find(const StringName &p_tag) {
	HashMap<StringName, RegistryEntry>::Iterator it = entries().find(p_tag);
	return it ? &it->value.def : nullptr;
}

Ref<Script> ComponentRegistry::load_script(const StringName &p_tag) {
	ensure_scanned();
	const ComponentDefinition *def = find(p_tag);
	if (!def) {
		return Ref<Script>();
	}
	if (def->script.is_valid()) {
		return def->script;
	}
	if (def->no_script) {
		return Ref<Script>();
	}
	Vector<String> candidates;
	if (!def->script_path.is_empty()) {
		candidates.push_back(def->script_path);
	} else if (!def->html_path.is_empty()) {
		const String base = def->html_path.get_basename();
		candidates.push_back(base + ".gd");
		candidates.push_back(base + ".gdb");
	}
	for (const String &c : candidates) {
		if (ResourceLoader::exists(c) || FileAccess::exists(c)) {
			Ref<Script> s = ResourceLoader::load(c);
			if (s.is_valid()) {
				return s;
			}
		}
	}
	return Ref<Script>();
}

Vector<String> ComponentRegistry::get_tags() {
	ensure_scanned();
	Vector<String> tags;
	for (const KeyValue<StringName, RegistryEntry> &kv : entries()) {
		tags.push_back(String(kv.key));
	}
	tags.sort();
	return tags;
}

// The static methods HtmlView exposes (declared in html_view.h).

void HtmlView::register_component(const String &p_tag, const String &p_html_path, const String &p_script_path) {
	ComponentRegistry::register_path(p_tag, p_html_path, p_script_path);
}

void HtmlView::register_component_source(const String &p_tag, const String &p_html, const Ref<Script> &p_script) {
	ComponentRegistry::register_source(p_tag, p_html, p_script);
}

void HtmlView::unregister_component(const String &p_tag) {
	ComponentRegistry::unregister(p_tag);
}

void HtmlView::rescan_components() {
	ComponentRegistry::rescan();
}

PackedStringArray HtmlView::get_registered_components() {
	PackedStringArray r;
	for (const String &t : ComponentRegistry::get_tags()) {
		r.push_back(t);
	}
	return r;
}

// ---------------------------------------------------------------------------------------------------------------------
// Scoping a component's CSS (CSS Scoping: :host, and an author sheet that only applies inside its component)
//
// Every style rule's selectors get `:where(<tag>) ` in front, which adds no specificity, so `.icon` in a component keeps the
// specificity of `.icon` and a rule in the document wins a tie, as an outer rule beats an inner one with shadow DOM. A
// selector that starts with `:host` or `:host(<compound>)` is rewritten to `:where(<tag>)` / `:where(<tag>):is(<compound>)`
// instead (the host element itself, plus whatever follows). At-rules that hold style rules (@media, @supports, @container,
// @layer) are walked into; the others (@keyframes, @font-face, ...) are copied as they are. Nested rules inside a style
// rule are relative to it and stay untouched.

static String scope_selector(const String &p_selector, const String &p_tag) {
	int b = 0;
	while (b < p_selector.length() && (p_selector[b] == ' ' || p_selector[b] == '\t' || p_selector[b] == '\n' || p_selector[b] == '\r')) {
		b++;
	}
	const String lead = p_selector.substr(0, b);
	const String sel = p_selector.substr(b);
	if (sel.is_empty()) {
		return p_selector;
	}
	const String where = ":where(" + p_tag + ")";
	if (sel.begins_with(":host")) {
		const String rest = sel.substr(5);
		if (rest.begins_with("(")) {
			int depth = 0;
			int close = -1;
			for (int i = 0; i < rest.length(); i++) {
				if (rest[i] == '(') {
					depth++;
				} else if (rest[i] == ')' && --depth == 0) {
					close = i;
					break;
				}
			}
			if (close > 0) {
				return lead + where + ":is(" + rest.substr(1, close - 1) + ")" + rest.substr(close + 1);
			}
			return p_selector;
		}
		if (rest.is_empty() || !(rest[0] == '-' || rest[0] == '_' || (rest[0] >= 'a' && rest[0] <= 'z') || (rest[0] >= 'A' && rest[0] <= 'Z') || (rest[0] >= '0' && rest[0] <= '9'))) {
			return lead + where + rest;
		}
		return p_selector; // :host-context() and friends: not supported, the rule drops like any unknown selector.
	}
	return lead + where + " " + sel;
}

// Index of the end of the prelude that starts at p_from: the first '{' or ';' outside strings, comments and brackets, or the
// length of the text.
static int find_prelude_end(const String &p_s, int p_from) {
	const int n = p_s.length();
	int depth = 0;
	for (int i = p_from; i < n; i++) {
		const char32_t c = p_s[i];
		if (c == '\\') {
			i++;
		} else if (c == '"' || c == '\'') {
			for (i++; i < n && p_s[i] != c; i++) {
				if (p_s[i] == '\\') {
					i++;
				}
			}
		} else if (c == '/' && i + 1 < n && p_s[i + 1] == '*') {
			const int e = p_s.find("*/", i + 2);
			i = e < 0 ? n : e + 1;
		} else if (c == '(' || c == '[') {
			depth++;
		} else if (c == ')' || c == ']') {
			depth = MAX(0, depth - 1);
		} else if (depth == 0 && (c == '{' || c == ';' || c == '}')) {
			return i;
		}
	}
	return n;
}

// Index just past the '}' that closes the block whose '{' is at p_open (or the length of the text).
static int skip_block(const String &p_s, int p_open) {
	const int n = p_s.length();
	int depth = 0;
	for (int i = p_open; i < n; i++) {
		const char32_t c = p_s[i];
		if (c == '\\') {
			i++;
		} else if (c == '"' || c == '\'') {
			for (i++; i < n && p_s[i] != c; i++) {
				if (p_s[i] == '\\') {
					i++;
				}
			}
		} else if (c == '/' && i + 1 < n && p_s[i + 1] == '*') {
			const int e = p_s.find("*/", i + 2);
			i = e < 0 ? n : e + 1;
		} else if (c == '{') {
			depth++;
		} else if (c == '}' && --depth == 0) {
			return i + 1;
		}
	}
	return n;
}

static String scope_selector_list(const String &p_prelude, const String &p_tag) {
	String out;
	int start = 0;
	int depth = 0;
	for (int i = 0; i <= p_prelude.length(); i++) {
		const char32_t c = i < p_prelude.length() ? p_prelude[i] : U',';
		if (c == '"' || c == '\'') {
			for (i++; i < p_prelude.length() && p_prelude[i] != c; i++) {
				if (p_prelude[i] == '\\') {
					i++;
				}
			}
		} else if (c == '(' || c == '[') {
			depth++;
		} else if (c == ')' || c == ']') {
			depth = MAX(0, depth - 1);
		} else if (c == ',' && depth == 0) {
			out += scope_selector(p_prelude.substr(start, i - start), p_tag);
			if (i < p_prelude.length()) {
				out += ",";
			}
			start = i + 1;
		}
	}
	return out;
}

static void scope_rule_list(const String &p_s, int &r_i, const String &p_tag, bool p_in_block, String &r_out) {
	const int n = p_s.length();
	while (r_i < n) {
		const char32_t c = p_s[r_i];
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
			r_out += String::chr(c);
			r_i++;
			continue;
		}
		if (c == '/' && r_i + 1 < n && p_s[r_i + 1] == '*') {
			const int e = p_s.find("*/", r_i + 2);
			const int end = e < 0 ? n : e + 2;
			r_out += p_s.substr(r_i, end - r_i);
			r_i = end;
			continue;
		}
		if (c == '}') {
			if (p_in_block) {
				return;
			}
			r_i++; // A stray '}' at the top level: dropped, as the CSS parser would.
			continue;
		}
		const int start = r_i;
		const int end = find_prelude_end(p_s, r_i);
		const String prelude = p_s.substr(start, end - start);
		if (end >= n || p_s[end] == ';' || p_s[end] == '}') {
			r_out += prelude;
			if (end < n && p_s[end] == ';') {
				r_out += ";";
			}
			r_i = end < n && p_s[end] != '}' ? end + 1 : end;
			if (end < n && p_s[end] == '}') {
				if (p_in_block) {
					return;
				}
				r_i++;
			}
			continue;
		}
		// A block follows.
		if (prelude.begins_with("@")) {
			int k = 1;
			while (k < prelude.length() && (prelude[k] == '-' || prelude[k] == '_' || (prelude[k] >= 'a' && prelude[k] <= 'z') || (prelude[k] >= 'A' && prelude[k] <= 'Z'))) {
				k++;
			}
			const String name = prelude.substr(1, k - 1).to_lower();
			if (name == "media" || name == "supports" || name == "container" || name == "layer" || name == "document") {
				r_out += prelude + "{";
				r_i = end + 1;
				scope_rule_list(p_s, r_i, p_tag, true, r_out);
				r_out += "}";
				if (r_i < n && p_s[r_i] == '}') {
					r_i++;
				}
				continue;
			}
			const int block_end = skip_block(p_s, end);
			r_out += p_s.substr(start, block_end - start);
			r_i = block_end;
			continue;
		}
		const int block_end = skip_block(p_s, end);
		r_out += scope_selector_list(prelude, p_tag) + p_s.substr(end, block_end - end);
		r_i = block_end;
	}
}

static String scope_css(const String &p_css, const String &p_tag) {
	String out;
	int i = 0;
	scope_rule_list(p_css, i, p_tag, false, out);
	return out;
}

String html_ui_scope_component_css(const String &p_css, const String &p_tag) {
	return scope_css(p_css, p_tag);
}

// ---------------------------------------------------------------------------------------------------------------------
// Templates

static const StringName &tag_style() {
	static const StringName s("style");
	return s;
}
static const StringName &tag_link() {
	static const StringName s("link");
	return s;
}
static const StringName &tag_script() {
	static const StringName s("script");
	return s;
}
static const StringName &tag_template() {
	static const StringName s("template");
	return s;
}
static const StringName &tag_slot() {
	static const StringName s("slot");
	return s;
}

static String read_text_file(const String &p_path) {
	if (p_path.is_empty()) {
		return String();
	}
	if (!FileAccess::exists(p_path) && !ResourceLoader::exists(p_path)) {
		return String(); // the caller says so, with the page and the line; not the loader's own "Failed loading resource"
	}
	Ref<HtmlDocument> doc = ResourceLoader::load(p_path, "HtmlDocument");
	if (doc.is_valid()) {
		return doc->get_source();
	}
	Error err = OK;
	const String text = FileAccess::get_file_as_string(p_path, &err);
	return err == OK ? text : String();
}

ViewComponents::Template *ViewComponents::_get_template(HtmlView &p_view, const StringName &p_tag, const ComponentDefinition &p_def) {
	HashMap<StringName, Template>::Iterator it = templates.find(p_tag);
	if (it && it->value.definition_version == p_def.version) {
		return it->value.valid ? &it->value : nullptr;
	}
	if (it) {
		_destroy_template(p_view, it->value);
		templates.remove(it);
	}
	Template t;
	t.definition_version = p_def.version;
	t.valid = _load_template(p_view, p_tag, p_def, t);
	templates[p_tag] = t;
	Template *r = &templates[p_tag];
	return r->valid ? r : nullptr;
}

void ViewComponents::_destroy_template(HtmlView &p_view, Template &r_template) {
	Dom &dom = p_view.get_dom();
	for (const NodeId n : r_template.nodes) {
		if (dom.is_alive(n)) {
			dom.destroy_subtree(n);
		}
	}
	r_template.nodes.clear();
	if (r_template.sheet.is_valid()) {
		for (int i = 0; i < sheets.size(); i++) {
			if (sheets[i] == r_template.sheet) {
				sheets.remove_at(i);
				break;
			}
		}
		r_template.sheet.unref();
		p_view.invalidate_sheets();
	}
}

bool ViewComponents::_load_template(HtmlView &p_view, const StringName &p_tag, const ComponentDefinition &p_def, Template &r_template) {
	Dom &dom = p_view.get_dom();
	const String source = p_def.from_source ? p_def.html_source : read_text_file(p_def.html_path);
	if (!p_def.from_source && source.is_empty()) {
		_report(p_view, HtmlConsole::LEVEL_WARNING, p_tag, vformat("its template '%s' could not be read, so the element stays empty.", p_def.html_path), "Check the path the component was registered with, and that the file is in the project (an export includes .html files only if the export filter lists them).");
		return false;
	}

	// Parse as the inner HTML of a <div>, into the view's own DOM, detached.
	const NodeId context = dom.create_element(SNAME("div"));
	Vector<NodeId> fresh;
	const Error err = html_parse_fragment(source, dom, context, fresh);
	dom.destroy_subtree(context);
	if (err != OK) {
		_report(p_view, HtmlConsole::LEVEL_WARNING, p_tag, vformat("its template '%s' could not be parsed, so the element stays empty.", p_def.html_path), "Check that the file is valid UTF-8 HTML.");
		return false;
	}

	// A <template> wrapper is optional: its contents are the template.
	Vector<NodeId> top;
	for (const NodeId n : fresh) {
		if (dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == tag_template()) {
			for (NodeId c = dom.get(n).first_child; c != INVALID_NODE;) {
				const NodeId next = dom.get(c).next_sibling;
				dom.remove_child(c);
				top.push_back(c);
				c = next;
			}
			dom.destroy_subtree(n);
		} else {
			top.push_back(n);
		}
	}

	// Styles, stylesheet links and scripts leave the template: the styles become one scoped sheet, a script's text is ignored
	// (the component script is the .gd beside the .html).
	String css;
	const String base_dir = p_def.html_path.get_base_dir();
	Vector<NodeId> extracted;
	for (const NodeId t : top) {
		for (NodeId n = t; n != INVALID_NODE; n = dom.next_in_tree_order(n, t)) {
			if (dom.get(n).type != NODE_ELEMENT) {
				continue;
			}
			const StringName &tag = dom.get(n).tag;
			if (tag == tag_style() || tag == tag_link() || tag == tag_script()) {
				extracted.push_back(n);
			}
		}
	}
	for (const NodeId n : extracted) {
		const StringName tag = dom.get(n).tag;
		if (tag == tag_style()) {
			css += dom.get_text_content(n) + "\n";
		} else if (tag == tag_link()) {
			const String *rel = dom.get_attribute(n, SNAME("rel"));
			const String *href = dom.get_attribute(n, SNAME("href"));
			if (rel && href && (" " + rel->to_lower() + " ").contains(" stylesheet ") && !href->contains("://") && !href->begins_with("data:")) {
				const String path = href->begins_with("res://") || p_def.html_path.is_empty() ? *href : base_dir.path_join(*href).simplify_path();
				// A confined mod's template takes no file from outside its own folder (the sandbox does not see this read).
				if (!p_def.confined || (path.begins_with(base_dir + "/") && !path.contains(".."))) {
					css += read_text_file(path) + "\n";
				}
			}
		}
		if (dom.is_alive(n)) {
			dom.destroy_subtree(n);
		}
	}
	Vector<NodeId> kept;
	for (const NodeId t : top) {
		if (dom.is_alive(t)) {
			kept.push_back(t);
		}
	}
	r_template.nodes = kept;

	if (!css.strip_edges().is_empty()) {
		Ref<CssStyleSheet> sheet;
		sheet.instantiate();
		sheet->set_source(scope_css(css, String(p_tag)));
		if (p_def.confined && p_view.get_mod_page() != p_def.owner_mod) {
			sheet->confine_tag = p_tag; // its rules apply inside the component only (task 829)
		}
		sheets.push_back(sheet);
		r_template.sheet = sheet;
		p_view.invalidate_sheets();
	}

	// The script: given directly, or named, or a .gd/.gdb of the same base name beside the .html.
	r_template.script = p_def.script;
	if (r_template.script.is_null() && !p_def.no_script) {
		Vector<String> candidates;
		if (!p_def.script_path.is_empty()) {
			candidates.push_back(p_def.script_path);
		} else if (!p_def.html_path.is_empty()) {
			const String base = p_def.html_path.get_basename();
			candidates.push_back(base + ".gd");
			candidates.push_back(base + ".gdb");
		}
		for (const String &c : candidates) {
			if (ResourceLoader::exists(c) || FileAccess::exists(c)) {
				Ref<Script> s = ResourceLoader::load(c);
				if (s.is_valid()) {
					r_template.script = s;
					break;
				}
				_report(p_view, HtmlConsole::LEVEL_WARNING, p_tag, vformat("its script '%s' could not be loaded, so the component has no behaviour.", c), "Open the script in the editor: a parse error in it is the usual cause.");
			}
		}
	}
	ComponentProps::collect(r_template.script, r_template.exports);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Instances

bool ViewComponents::_is_attached(const HtmlView &p_view, NodeId p_node) const {
	const Dom &dom = const_cast<HtmlView &>(p_view).get_dom();
	for (NodeId n = p_node; n != INVALID_NODE; n = dom.get(n).parent) {
		if (n == dom.get_document()) {
			return true;
		}
	}
	return false;
}

NodeId ViewComponents::_clone(HtmlView &p_view, NodeId p_source, NodeId p_host, bool p_inert) {
	Dom &dom = p_view.get_dom();
	if (dom.is_full()) {
		p_view.report_problem(HtmlConsole::LEVEL_WARNING, String(), 0, 0, INVALID_NODE, String(), vformat("the page has reached %d nodes (html_ui/limits/max_dom_nodes); no more are made from templates.", dom.get_max_nodes()), "Raise the limit, or show fewer rows at once (a bind:for over a page of items rather than all of them).");
		return INVALID_NODE;
	}
	// Copies first: creating nodes can reallocate the arena and invalidate references into it.
	const NodeType type = dom.get(p_source).type;
	if (type == NODE_TEXT) {
		const NodeId text = dom.create_text(dom.get(p_source).text);
		dom.get_mut(text).from_template = true;
		dom.get_mut(text).inert = p_inert;
		scope_of[text] = p_host; // its {{ }} reads the component, like its elements' bindings
		return text;
	}
	if (type != NODE_ELEMENT) {
		return INVALID_NODE; // Comments do not make it into instances.
	}
	const StringName tag = dom.get(p_source).tag;
	const NodeId clone = dom.create_element(tag);
	dom.get_mut(clone).inert = p_inert;
	dom.materialize_style_text(p_source);
	for (uint32_t i = 0; i < dom.get(p_source).attributes.size(); i++) {
		const Attribute a = dom.get(p_source).attributes[i];
		dom.set_attribute(clone, a.name, a.value);
	}
	scope_of[clone] = p_host;
	for (NodeId c = dom.get(p_source).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
		const NodeId child = _clone(p_view, c, p_host, p_inert);
		if (child != INVALID_NODE) {
			dom.append_child(clone, child);
		}
	}
	return clone;
}

void ViewComponents::_forget_subtree(Dom &p_dom, NodeId p_root) {
	for (NodeId n = p_root; n != INVALID_NODE; n = p_dom.next_in_tree_order(n, p_root)) {
		scope_of.erase(n);
	}
}

// Shadow-DOM style slot assignment, done by moving nodes: the host's original children go to the template's <slot>s (the
// first slot with a given name takes them; the default slot takes text and every element without a `slot` attribute), the
// <slot> element itself is replaced by what it holds, and a slot nothing was assigned to keeps its fallback content.
// Children no slot wants are removed.
void ViewComponents::_distribute_slots(HtmlView &p_view, NodeId p_host, Vector<NodeId> &p_light) {
	Dom &dom = p_view.get_dom();
	static const StringName name_attr("name"), slot_attr("slot");

	Vector<NodeId> slots;
	Vector<uint32_t> generations;
	for (NodeId n = dom.next_in_tree_order(p_host, p_host); n != INVALID_NODE; n = dom.next_in_tree_order(n, p_host)) {
		if (dom.get(n).type == NODE_ELEMENT && dom.get(n).tag == tag_slot()) {
			slots.push_back(n);
			generations.push_back(dom.get(n).generation);
		}
	}
	LocalVector<bool> taken;
	taken.resize(p_light.size());
	for (uint32_t i = 0; i < taken.size(); i++) {
		taken[i] = false;
	}

	for (int s = 0; s < slots.size(); s++) {
		const NodeId slot = slots[s];
		if (!dom.is_alive(slot, generations[s])) {
			continue; // Inside the fallback content of a slot that was replaced.
		}
		const String *name_value = dom.get_attribute(slot, name_attr);
		const String name = name_value ? *name_value : String();
		const NodeId parent = dom.get(slot).parent;
		if (parent == INVALID_NODE) {
			continue;
		}
		bool any = false;
		for (int i = 0; i < p_light.size(); i++) {
			if (taken[i]) {
				continue;
			}
			const NodeId l = p_light[i];
			bool match = false;
			if (dom.get(l).type == NODE_ELEMENT) {
				const String *sv = dom.get_attribute(l, slot_attr);
				match = (sv ? *sv : String()) == name;
			} else {
				match = dom.get(l).type == NODE_TEXT && name.is_empty();
			}
			if (!match) {
				continue;
			}
			taken[i] = true;
			any = true;
			dom.insert_before(parent, l, slot);
		}
		if (!any) {
			// Fallback content stays where the slot was.
			for (NodeId c = dom.get(slot).first_child; c != INVALID_NODE;) {
				const NodeId next = dom.get(c).next_sibling;
				dom.remove_child(c);
				dom.insert_before(parent, c, slot);
				c = next;
			}
		}
		_forget_subtree(dom, slot);
		dom.destroy_subtree(slot);
	}

	for (int i = 0; i < p_light.size(); i++) {
		if (!taken[i]) {
			const NodeId l = p_light[i];
			if (dom.get(l).type == NODE_ELEMENT) {
				print_verbose(vformat("HtmlView: <%s> child <%s> has no matching <slot> in the component and was removed.", String(dom.get(p_host).tag), String(dom.get(l).tag)));
			}
			p_view.notify_subtree_removed(l);
			dom.destroy_subtree(l);
		}
	}
}

void ViewComponents::_expand(HtmlView &p_view, NodeId p_host, const Template &p_template, bool p_inert) {
	Dom &dom = p_view.get_dom();
	Vector<NodeId> light;
	for (NodeId c = dom.get(p_host).first_child; c != INVALID_NODE;) {
		const NodeId next = dom.get(c).next_sibling;
		dom.remove_child(c);
		if (dom.get(c).type != NODE_COMMENT) {
			light.push_back(c);
		} else {
			dom.destroy_subtree(c);
		}
		c = next;
	}
	for (const NodeId t : p_template.nodes) {
		const NodeId c = _clone(p_view, t, p_host, p_inert);
		if (c != INVALID_NODE) {
			dom.append_child(p_host, c);
		}
	}
	_distribute_slots(p_view, p_host, light);

	// Form controls need their state bits set from their attributes, as after a load.
	static const StringName tag_input("input"), tag_button("button"), tag_select("select"), tag_textarea("textarea");
	for (NodeId n = dom.next_in_tree_order(p_host, p_host); n != INVALID_NODE; n = dom.next_in_tree_order(n, p_host)) {
		if (dom.get(n).type == NODE_ELEMENT && scope_of.has(n)) {
			const StringName &t = dom.get(n).tag;
			if (t == tag_input || t == tag_button || t == tag_select || t == tag_textarea) {
				p_view.note_node_changed(n);
			}
		}
	}
}

// A problem with a component, told at the element that uses it (the first one, for a template: it is loaded once).
void ViewComponents::_report(HtmlView &p_view, HtmlConsole::Level p_level, const StringName &p_tag, const String &p_what, const String &p_fix) {
	int line = 0, column = 0;
	p_view.source_place(use_site, StringName(), line, column);
	p_view.report_problem(p_level, String(), line, column, use_site, vformat("<%s>", String(p_tag)), p_what, p_fix);
}

Ref<RefCounted> ViewComponents::_instantiate_script(HtmlView &p_view, const Ref<Script> &p_script, const String &p_tag) {
	if (p_script.is_valid() && !p_script->can_instantiate() && !ScriptServer::is_scripting_enabled()) {
		print_verbose(vformat("HtmlView: component <%s>: its script does not run here (scripting is off, as in the editor for scripts that are not @tool).", p_tag));
		return Ref<RefCounted>();
	}
	if (p_script.is_null() || !p_script->can_instantiate()) {
		_report(p_view, HtmlConsole::LEVEL_WARNING, p_tag, vformat("its script%s cannot be instantiated, so the component has no behaviour.", p_script.is_valid() ? " '" + p_script->get_path() + "'" : String()), "Open the script in the editor: a parse error in it is the usual cause.");
		return Ref<RefCounted>();
	}
	const StringName base = p_script->get_instance_base_type();
	Object *o = base.is_empty() ? nullptr : ClassDB::instantiate(base);
	RefCounted *rc = Object::cast_to<RefCounted>(o);
	if (!rc) {
		if (o) {
			memdelete(o);
		}
		_report(p_view, HtmlConsole::LEVEL_WARNING, p_tag, vformat("its script '%s' extends %s, but a component's script must extend RefCounted or HtmlComponent.", p_script->get_path(), String(base)), "Change its first line to `extends HtmlComponent`.");
		return Ref<RefCounted>();
	}
	// Referenced before the script goes on: attaching a script to a fresh RefCounted drops the engine's initial reference.
	Ref<RefCounted> ref(rc);
	o->set_script(p_script);
	return ref;
}

void ViewComponents::_call(HtmlView &p_view, Object *p_object, const StringName &p_method, const Variant *p_args, int p_argc) {
	if (!p_object) {
		return;
	}
	ScriptInstance *si = p_object->get_script_instance();
	if (!si || !si->has_method(p_method)) {
		return;
	}
	// A method may take fewer parameters than the engine offers (`_ready()` without the host).
	bool valid = false;
	int argc = p_object->get_method_argument_count(p_method, &valid);
	if (!valid || argc > p_argc) {
		argc = p_argc;
	}
	const Variant *ptrs[3] = { nullptr, nullptr, nullptr };
	for (int i = 0; i < argc && i < 3; i++) {
		ptrs[i] = &p_args[i];
	}
	Callable::CallError ce;
	const Variant **args_for_text = argc > 0 ? ptrs : nullptr;
	const ModSandbox::HostCall host_call;
	si->callp(p_method, argc > 0 ? ptrs : nullptr, argc, ce);
	if (ce.error != Callable::CallError::CALL_OK) {
		// Why: a wrong argument count, a wrong type, or a method the script lost. The script's own errors inside the method are
		// printed by the engine where they happen and do not end up here.
		const String detail = Variant::get_call_error_text(p_object, p_method, args_for_text, argc, ce);
		p_view.report_problem(HtmlConsole::LEVEL_ERROR, String(), 0, 0, INVALID_NODE, vformat("component method '%s'", String(p_method)), vformat("the call failed: %s", detail), "Check the method's parameters: the engine calls it with the component's host, or with no arguments.");
	}
}

void ViewComponents::expand_all(HtmlView &p_view) {
	expand_subtree(p_view, p_view.get_dom().get_document());
}

void ViewComponents::expand_subtree(HtmlView &p_view, NodeId p_root) {
	if (ComponentRegistry::is_empty()) {
		return;
	}
	Dom &dom = p_view.get_dom();
	if (p_root == INVALID_NODE || !dom.is_alive(p_root) || !_is_attached(p_view, p_root)) {
		return;
	}
	ERR_FAIL_COND_MSG(depth > 16, "HtmlView: components expand each other too deeply (a component script keeps creating component elements).");
	depth++;

	struct Fresh {
		NodeId node = INVALID_NODE;
		uint32_t generation;
	};
	Vector<Fresh> fresh;
	for (NodeId n = p_root; n != INVALID_NODE; n = dom.next_in_tree_order(n, p_root)) {
		if (dom.get(n).type != NODE_ELEMENT) {
			continue;
		}
		const StringName tag = dom.get(n).tag;
		const ComponentDefinition *def = ComponentRegistry::find(tag);
		if (!def) {
			continue;
		}
		// A page of a mod (HtmlMod::load_page) uses the components of its own mod and the game's, never another mod's (task 798).
		if (!def->owner_mod.is_empty() && !p_view.get_component_scope().is_empty() && def->owner_mod != p_view.get_component_scope()) {
			continue;
		}
		if (!_may_place(p_view, n, *def, dom.get(n).tag)) {
			continue;
		}
		// A confined mod's template may name files the engine loads (a .tres can carry a script): only a view's sandbox refuses those.
		if (def->confined && !p_view.get_sandbox()) {
			if (!instances.has(n) || instances[n].generation != dom.get(n).generation) {
				use_site = n;
				_report(p_view, HtmlConsole::LEVEL_WARNING, tag, "belongs to a mod without the FULL policy, so it is shown only in a view with `sandbox` on.", "Turn on HtmlView.sandbox (and list what its pages may call), or give the mod the FULL policy.");
				Instance refused;
				refused.generation = dom.get(n).generation;
				refused.tag = tag;
				instances[n] = refused;
			}
			continue;
		}
		// A component in a bind:for template (on it or on an element around it) is not expanded: it is a pattern the rows are cloned from, and
		// every row expands its own copy once it is in the page. An expanded pattern would hand each row a clone of the expanded content, whose
		// bindings the row scan registers (and evaluates) against a host that is not the clone's before the row's own expansion replaces it (task 773).
		static const StringName attr_bind_for("bind:for");
		bool in_list_template = false;
		for (NodeId a = n; a != INVALID_NODE; a = dom.get(a).parent) {
			if (dom.get(a).type == NODE_ELEMENT && dom.has_attribute(a, attr_bind_for)) {
				in_list_template = true;
				break;
			}
		}
		if (in_list_template) {
			continue;
		}
		HashMap<NodeId, Instance>::Iterator existing = instances.find(n);
		if (existing) {
			if (existing->value.generation == dom.get(n).generation) {
				if (!existing->value.detached) {
					continue;
				}
				// Put back after remove(): the content is already expanded, the script starts again.
				existing->value.detached = false;
				const ComponentDefinition back_def = *def;
				use_site = n;
				Template *back = _get_template(p_view, tag, back_def);
				const Ref<Script> back_script = back ? back->script : Ref<Script>();
				if (back_script.is_valid()) {
					const uint32_t generation = dom.get(n).generation;
					const Ref<RefCounted> object = _instantiate_script(p_view, back_script, String(tag));
					HashMap<NodeId, Instance>::Iterator again = instances.find(n);
					if (again && again->value.generation == generation) {
						again->value.object = object;
						fresh.push_back({ n, generation });
					}
				}
				continue;
			}
			instances.remove(existing); // A stale entry of a destroyed node whose index was reused.
		}
		Instance inst;
		inst.generation = dom.get(n).generation;
		inst.tag = tag;

		// A component containing itself would never stop expanding.
		bool recursive = false;
		for (NodeId p = dom.get(n).parent; p != INVALID_NODE; p = dom.get(p).parent) {
			HashMap<NodeId, Instance>::Iterator pi = instances.find(p);
			if (pi && pi->value.tag == tag) {
				recursive = true;
				break;
			}
		}
		if (recursive) {
			use_site = n;
			_report(p_view, HtmlConsole::LEVEL_ERROR, tag, "contains itself, so the inner one is not expanded.", "Remove the <" + String(tag) + "> element from its own template.");
			instances[n] = inst;
			continue;
		}
		const ComponentDefinition def_copy = *def; // The registry may change while scripts run.
		use_site = n; // where a problem with its template or script is told (an expansion below may have moved it)
		Template *tmpl = _get_template(p_view, tag, def_copy);
		if (!tmpl) {
			instances[n] = inst;
			continue;
		}
		const bool mod_markup = def_copy.confined && p_view.get_mod_page() != def_copy.owner_mod;
		_expand(p_view, n, *tmpl, mod_markup);
		// The outermost confined host is what the mod's painting stays inside (task 829).
		const bool mod_box = mod_markup && !dom.get(n).inert;
		if (mod_box != dom.get(n).mod_box) {
			dom.get_mut(n).mod_box = mod_box;
			dom.has_mod_boxes = dom.has_mod_boxes || mod_box;
			p_view.note_node_changed(n);
		}
		inst.expanded = true;
		const Ref<Script> script = tmpl->script; // Copied: `_init` may run code that adds templates.
		if (script.is_valid()) {
			use_site = n;
			inst.object = _instantiate_script(p_view, script, String(tag));
		}
		instances[n] = inst;
		fresh.push_back({ n, inst.generation });
	}
	if (!fresh.is_empty()) {
		p_view.queue_update();
	}

	// `_ready`, innermost first (the hosts were found outermost first), once everything is in place.
	for (int i = fresh.size() - 1; i >= 0; i--) {
		const Fresh &f = fresh[i];
		if (!dom.is_alive(f.node, f.generation)) {
			continue;
		}
		HashMap<NodeId, Instance>::Iterator it = instances.find(f.node);
		if (!it) {
			continue;
		}
		it->value.ready = true;
		Ref<RefCounted> object = it->value.object;
		if (object.is_null()) {
			continue;
		}
		Ref<HtmlElement> host = p_view.get_element_handle(f.node);
		HtmlComponent *base = Object::cast_to<HtmlComponent>(object.ptr());
		if (base) {
			base->set_host(host);
		}
		_apply_attributes(p_view, f.node);
		if (!dom.is_alive(f.node, f.generation)) {
			continue;
		}
		const Variant args[3] = { host, Variant(), Variant() };
		_call(p_view, object.ptr(), SNAME("_ready"), args, 1);
	}
	depth--;
}

void ViewComponents::subtree_removed(HtmlView &p_view, NodeId p_root) {
	if (instances.is_empty() && scope_of.is_empty()) {
		return;
	}
	Dom &dom = p_view.get_dom();
	if (!dom.is_alive(p_root)) {
		return;
	}
	Vector<Ref<RefCounted>> objects;
	for (NodeId n = p_root; n != INVALID_NODE; n = dom.next_in_tree_order(n, p_root)) {
		scope_of.erase(n);
		HashMap<NodeId, Instance>::Iterator it = instances.find(n);
		if (it) {
			if (it->value.object.is_valid() && it->value.ready) {
				objects.push_back(it->value.object);
			}
			instances.remove(it);
		}
	}
	// After the bookkeeping, because a script's `_removed` may touch the DOM.
	for (const Ref<RefCounted> &o : objects) {
		_call(p_view, o.ptr(), SNAME("_removed"), nullptr, 0);
	}
}

void ViewComponents::subtree_detached(HtmlView &p_view, NodeId p_root) {
	Dom &dom = p_view.get_dom();
	if (instances.is_empty() || !dom.is_alive(p_root)) {
		return;
	}
	Vector<Ref<RefCounted>> objects;
	for (NodeId n = p_root; n != INVALID_NODE; n = dom.next_in_tree_order(n, p_root)) {
		HashMap<NodeId, Instance>::Iterator it = instances.find(n);
		if (it && it->value.generation == dom.get(n).generation) {
			if (it->value.object.is_valid() && it->value.ready) {
				objects.push_back(it->value.object);
			}
			it->value.object = Ref<RefCounted>();
			it->value.ready = false;
			it->value.detached = true;
		}
	}
	for (const Ref<RefCounted> &o : objects) {
		_call(p_view, o.ptr(), SNAME("_removed"), nullptr, 0);
	}
}

void ViewComponents::clear(HtmlView &p_view, bool p_notify) {
	Vector<Ref<RefCounted>> objects;
	if (p_notify) {
		for (const KeyValue<NodeId, Instance> &kv : instances) {
			if (kv.value.object.is_valid() && kv.value.ready) {
				objects.push_back(kv.value.object);
			}
		}
	}
	instances.clear();
	scope_of.clear();
	templates.clear(); // Their nodes live in the Dom, which the caller is about to clear.
	if (!sheets.is_empty()) {
		sheets.clear();
		p_view.invalidate_sheets();
	}
	for (const Ref<RefCounted> &o : objects) {
		_call(p_view, o.ptr(), SNAME("_removed"), nullptr, 0);
	}
}

const Vector<ComponentExport> *ViewComponents::_exports_of(NodeId p_node) const {
	HashMap<NodeId, Instance>::ConstIterator it = instances.find(p_node);
	if (!it || it->value.object.is_null()) {
		return nullptr;
	}
	HashMap<StringName, Template>::ConstIterator t = templates.find(it->value.tag);
	return t && !t->value.exports.is_empty() ? &t->value.exports : nullptr;
}

void ViewComponents::_assign_export(HtmlView &p_view, NodeId p_node, const ComponentExport &p_export, const StringName &p_attribute, const String *p_text, const Variant *p_value) {
	HashMap<NodeId, Instance>::Iterator it = instances.find(p_node);
	if (!it || it->value.object.is_null()) {
		return;
	}
	const Ref<RefCounted> object = it->value.object;
	const StringName tag = it->value.tag;
	Variant value;
	String what, fix;
	bool ok = true;
	bool reset = false;
	Variant filtered;
	if (p_value) {
		// What the game binds into a sandboxed mod's component reaches its script as what a granted object returns does.
		const ComponentDefinition *def = _definition_of(p_node);
		if (def && def->grants.is_valid()) {
			filtered = ModSandbox::filter_value(def->grants, *p_value);
			p_value = &filtered;
		}
	}
	if (p_text) {
		ok = ComponentProps::from_text(p_export, *p_text, value, what, fix, p_view.get_sandbox());
	} else if (p_value && !(p_value->get_type() == Variant::NIL && p_export.type != Variant::OBJECT && !p_export.is_variant)) {
		ok = ComponentProps::from_value(p_export, *p_value, value, what, fix, p_view.get_sandbox());
	} else {
		reset = true; // The attribute is gone (or a binding gave null to a variable that is not an object): the default comes back.
		HashMap<StringName, Variant>::Iterator d = it->value.defaults.find(p_export.name);
		if (!d) {
			return; // Never set: it still has its default.
		}
		value = d->value;
	}
	if (!ok) {
		String shown = p_text ? *p_text : String();
		if (p_value) {
			shown = String(*p_value);
			if (shown.length() > 60) {
				shown = shown.left(57) + "...";
			}
		}
		int line = 0, column = 0;
		p_view.source_place(p_node, p_attribute, line, column);
		p_view.report_problem(HtmlConsole::LEVEL_WARNING, String(), line, column, p_node, vformat("<%s %s=\"%s\">", String(tag), String(p_attribute), shown), what + " It keeps its default.", fix);
		return;
	}
	if (!reset && !it->value.defaults.has(p_export.name)) {
		it->value.defaults[p_export.name] = object->get(p_export.name);
	}
	bool valid = false;
	object->set(p_export.name, value, &valid); // The script's setter may run anything: the instance map is not touched after this.
	if (!valid) {
		int line = 0, column = 0;
		p_view.source_place(p_node, p_attribute, line, column);
		p_view.report_problem(HtmlConsole::LEVEL_WARNING, String(), line, column, p_node, vformat("<%s %s>", String(tag), String(p_attribute)), vformat("the script's variable '%s' did not take the value (it is %s).", String(p_export.name), ComponentProps::describe_type(p_export)), "Pass a value of the variable's type.");
	}
}

// Every attribute of a new instance's host that names an exported variable sets it, before `_ready`.
void ViewComponents::_apply_attributes(HtmlView &p_view, NodeId p_node) {
	const Vector<ComponentExport> *exports = _exports_of(p_node);
	if (!exports) {
		return;
	}
	const Vector<ComponentExport> list = *exports; // Copied: a setter may change the templates.
	Dom &dom = p_view.get_dom();
	struct Pair {
		StringName name;
		String value;
	};
	Vector<Pair> pairs;
	const uint32_t count = dom.get(p_node).attributes.size();
	for (uint32_t i = 0; i < count; i++) {
		const Attribute &a = dom.get(p_node).attributes[i];
		if (String(a.name).contains_char(':')) {
			continue; // bind: and on: are the page's own.
		}
		pairs.push_back({ a.name, a.value });
	}
	const NodeId node = p_node;
	const uint32_t generation = dom.get(p_node).generation;
	for (const Pair &pair : pairs) {
		if (const ComponentExport *e = ComponentProps::find(list, pair.name)) {
			if (!dom.is_alive(node, generation)) {
				return;
			}
			use_site = node;
			_assign_export(p_view, node, *e, pair.name, &pair.value, nullptr);
		}
	}
}

void ViewComponents::attribute_changed(HtmlView &p_view, NodeId p_node, const String &p_name, const String &p_old, const String &p_new, bool p_was_present, bool p_is_present) {
	if (p_old == p_new && p_was_present == p_is_present) {
		return;
	}
	HashMap<NodeId, Instance>::Iterator it = instances.find(p_node);
	if (!it || !it->value.ready || it->value.object.is_null()) {
		return;
	}
	Ref<RefCounted> object = it->value.object;
	if (!from_binding && !p_name.contains_char(':')) {
		if (const Vector<ComponentExport> *exports = _exports_of(p_node)) {
			if (const ComponentExport *e = ComponentProps::find(*exports, p_name)) {
				const ComponentExport copy = *e;
				_assign_export(p_view, p_node, copy, StringName(p_name), p_is_present ? &p_new : nullptr, nullptr);
			}
		}
	}
	const Variant args[3] = { p_name, p_old, p_new };
	_call(p_view, object.ptr(), SNAME("_attribute_changed"), args, 3);
}

ViewComponents::BindResult ViewComponents::bind_value(HtmlView &p_view, NodeId p_node, const String &p_name, const Variant &p_value) {
	const Vector<ComponentExport> *exports = _exports_of(p_node);
	if (!exports) {
		return BIND_NONE;
	}
	const ComponentExport *e = ComponentProps::find(*exports, p_name);
	if (!e) {
		return BIND_NONE;
	}
	const ComponentExport copy = *e;
	_assign_export(p_view, p_node, copy, StringName("bind:" + p_name), nullptr, &p_value);
	switch (p_value.get_type()) {
		case Variant::ARRAY:
		case Variant::DICTIONARY:
		case Variant::OBJECT:
		case Variant::CALLABLE:
		case Variant::SIGNAL:
		case Variant::PACKED_BYTE_ARRAY:
		case Variant::PACKED_INT32_ARRAY:
		case Variant::PACKED_INT64_ARRAY:
		case Variant::PACKED_FLOAT32_ARRAY:
		case Variant::PACKED_FLOAT64_ARRAY:
		case Variant::PACKED_STRING_ARRAY:
		case Variant::PACKED_VECTOR2_ARRAY:
		case Variant::PACKED_VECTOR3_ARRAY:
		case Variant::PACKED_COLOR_ARRAY:
		case Variant::PACKED_VECTOR4_ARRAY: {
			HashMap<NodeId, Instance>::Iterator it = instances.find(p_node);
			if (it && it->value.ready && it->value.object.is_valid()) {
				Ref<RefCounted> object = it->value.object;
				const Variant args[3] = { p_name, String(), String() };
				_call(p_view, object.ptr(), SNAME("_attribute_changed"), args, 3);
			}
			return BIND_DONE;
		}
		default:
			return BIND_TEXT;
	}
}

const ComponentDefinition *ViewComponents::_definition_of(NodeId p_host) const {
	HashMap<NodeId, Instance>::ConstIterator it = instances.find(p_host);
	return it ? ComponentRegistry::find(it->value.tag) : nullptr;
}

String ViewComponents::_mod_around(const HtmlView &p_view, NodeId p_node) const {
	const Dom &dom = p_view.get_dom();
	for (NodeId n = p_node; n != INVALID_NODE; n = dom.get(n).parent) {
		const ComponentDefinition *def = _definition_of(n);
		if (def && def->confined) {
			return def->owner_mod;
		}
	}
	return p_view.is_mod_page_confined() ? p_view.get_mod_page() : String();
}

bool ViewComponents::_in_game_template(NodeId p_node) const {
	HashMap<NodeId, NodeId>::ConstIterator host = scope_of.find(p_node);
	if (!host) {
		return false;
	}
	const ComponentDefinition *def = _definition_of(host->value);
	return def && !def->confined;
}

bool ViewComponents::_may_place(HtmlView &p_view, NodeId p_node, const ComponentDefinition &p_def, const StringName &p_tag) {
	// A confined mod's markup places only its own components and those the game granted it (task 827). Its markup is what is
	// inert, and, on its own page, everything that neither the game's code wrote nor a component of the game's made.
	const bool mod_wrote = p_view.get_dom().get(p_node).inert || (p_view.is_mod_page_confined() && host_writes == 0 && !_in_game_template(p_node));
	if (!mod_wrote) {
		return true;
	}
	const String mod = _mod_around(p_view, p_node);
	if (!mod.is_empty() && (p_def.owner_mod == mod || ComponentRegistry::is_granted_to_mod(mod, p_tag))) {
		return true;
	}
	_report(p_view, HtmlConsole::LEVEL_WARNING, p_tag, vformat("the markup of the mod '%s' may not place it, so the element stays empty.", mod), vformat("If mods may use it, call grant_component(\"%s\") on the HtmlMod before its page or component is shown.", String(p_tag)));
	return false;
}

bool ViewComponents::mod_script_may_set(const HtmlView &p_view, NodeId p_node, const String &p_name, String &r_why) const {
	const String mod = _mod_around(p_view, p_node);
	const ComponentDefinition *def = _definition_of(p_node);
	if (def && def->owner_mod != mod && !ComponentRegistry::is_granted_to_mod(mod, instances.find(p_node)->value.tag)) {
		r_why = vformat("A sandboxed mod's script may not set attributes on <%s>, a component the game has not granted it.", String(instances.find(p_node)->value.tag));
		return false;
	}
	if ((p_name.begins_with("on:") || p_name.begins_with("bind:")) && _in_game_template(p_node)) {
		r_why = vformat("A sandboxed mod's script may not set '%s' inside a component of the game's.", p_name);
		return false;
	}
	return true;
}

Object *ViewComponents::find_handler_object(NodeId p_node, const StringName &p_method) const {
	if (scope_of.is_empty()) {
		return nullptr;
	}
	HashMap<NodeId, NodeId>::ConstIterator s = scope_of.find(p_node);
	if (!s) {
		return nullptr;
	}
	HashMap<NodeId, Instance>::ConstIterator it = instances.find(s->value);
	if (!it || it->value.object.is_null()) {
		return nullptr;
	}
	ScriptInstance *si = it->value.object->get_script_instance();
	return si && si->has_method(p_method) ? it->value.object.ptr() : nullptr;
}

Object *ViewComponents::get_scope_object(NodeId p_node) const {
	if (scope_of.is_empty()) {
		return nullptr;
	}
	HashMap<NodeId, NodeId>::ConstIterator s = scope_of.find(p_node);
	if (!s) {
		return nullptr;
	}
	HashMap<NodeId, Instance>::ConstIterator it = instances.find(s->value);
	return it && it->value.object.is_valid() && it->value.object->get_script_instance() ? it->value.object.ptr() : nullptr;
}

Ref<RefCounted> ViewComponents::get_component(NodeId p_node) const {
	HashMap<NodeId, Instance>::ConstIterator it = instances.find(p_node);
	return it ? it->value.object : Ref<RefCounted>();
}
