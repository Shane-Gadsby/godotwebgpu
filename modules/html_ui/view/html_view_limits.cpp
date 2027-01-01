/**************************************************************************/
/*  html_view_limits.cpp                                                  */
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

#include "html_element.h"
#include "html_event.h"
#include "html_mods.h"
#include "html_mods_sandbox.h"
#include "html_view.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"

// Limits and sandbox for HtmlView (dom/html_limits.h): the properties, the @import loader, the time budget's "keep the last
// frame" behaviour. The caps themselves sit where the cost is: the parser (dom/html_parser.cpp), the CSS parser and selector
// matcher (css/), the style engine's animations, and the paint stage's image loading.

using namespace HtmlUI;

void HtmlView::_limits_changed() {
	dom.set_limits(limits.max_dom_nodes > 0 ? limits.max_dom_nodes : INT32_MAX, limits.max_dom_depth > 0 ? limits.max_dom_depth : INT32_MAX);
	style_engine.set_max_animations(limits.max_animations);
	gate.reset();
	update_suspended = false;
	warned_budget = false;
	sheets_dirty = true;
	paint_forced = true;
	queue_update();
}

void HtmlView::set_sandbox(bool p_sandbox) {
	limits.sandbox = p_sandbox;
	if (!p_sandbox) {
		_drop_sheets(sandbox_sheets);
	}
	_limits_changed();
}

// ---- The sandbox's call check ----

bool HtmlView::sandbox_allows_call(const Variant &p_receiver, const StringName &p_method, const Variant **p_args, int p_argc, Object *p_instance, String &r_reason) const {
	if (!limits.sandbox) {
		return true;
	}
	for (int i = 0; i < p_argc; i++) {
		const Variant::Type t = p_args[i]->get_type();
		if (t == Variant::CALLABLE || t == Variant::SIGNAL) {
			r_reason = vformat("'%s' was given a Callable or Signal, which a sandboxed page may not pass (it could call anything).", String(p_method));
			return false;
		}
	}
	switch (p_receiver.get_type()) {
		case Variant::CALLABLE:
		case Variant::SIGNAL:
			r_reason = vformat("a sandboxed page may not call '%s' on a Callable or Signal.", String(p_method));
			return false;
		case Variant::OBJECT: {
			Object *o = p_receiver.get_validated_object();
			if (!o) {
				return true; // freed: the call fails by itself
			}
			if (Object::cast_to<HtmlEvent>(o) || Object::cast_to<HtmlElement>(o)) {
				// The page's own event and elements. What they take is checked: set_model(), call('set_model', ...) and set('model', ...)
				// would otherwise aim a binding (which reads and writes properties) at any object a page can name.
				for (int i = 0; i < p_argc; i++) {
					String what;
					if (!_sandbox_object_arg_ok(*p_args[i], 0, what)) {
						r_reason = vformat("'%s' was given %s, which a sandboxed page may not pass to its elements: only elements and events, objects the game's scripts wrote, and the singletons the game lists in sandbox_allowed_calls.", String(p_method), what);
						return false;
					}
				}
				return true;
			}
			// A name starting with `_` is the script's own business: no page names one of its view's, component's or model's (task 937).
			// (`call("_x")` is the same request on a model the game also lists as an autoload.)
			if (o == p_instance || o == this || o == get_owner()) {
				const bool indirect = (p_method == SNAME("call") || p_method == SNAME("callv") || p_method == SNAME("call_deferred")) && p_argc > 0 && p_args[0]->is_string() && p_args[0]->operator String().begins_with("_");
				if (indirect || String(p_method).begins_with("_")) {
					ModSandbox::note_refusal(o);
					r_reason = vformat("'%s' is private: a sandboxed page may not call a method whose name starts with `_` (give the page a method with another name).", indirect ? p_args[0]->operator String() : String(p_method));
					return false;
				}
			}
			if (_sandbox_call_listed(o, p_method)) {
				return true; // the game's own allow list (sandbox_allowed_calls)
			}
			if (o == p_instance || o == this || o == get_owner()) {
				ScriptInstance *si = o->get_script_instance();
				if (si && si->has_method(p_method)) {
					return true; // a method the game's own script wrote for the page
				}
				r_reason = vformat("'%s' is not a method of the %s's script: a sandboxed page may call only the methods its own view, component or model scripts define, not the engine's.", String(p_method), o->get_class());
				return false;
			}
			r_reason = vformat("a sandboxed page may not call '%s' on a %s: it may call only the methods its own view, component or model scripts define, and the autoload methods the game lists in sandbox_allowed_calls (give the page a method on its model that does what it needs).", String(p_method), o->get_class());
			return false;
		}
		default:
			return true; // a String, an Array, a Vector2: nothing in them reaches outside the page
	}
}

// The functions of @GlobalScope a sandboxed page may not call. instance_from_id() finds any live object by its number, and the others
// make objects from text or bytes (str_to_var('Object(Node, ...)') sets any property of any class, and can claim a resource cache
// path so that a later load() returns the page's object); seed() and randomize() change the random numbers the game draws. The
// rest (math, strings, print, bytes_to_var and var_to_bytes without objects) reach nothing outside the page.
static bool sandbox_function_refused(const StringName &p_function) {
	static const char *refused[] = { "instance_from_id", "str_to_var", "bytes_to_var_with_objects", "var_to_bytes_with_objects", "seed", "randomize" };
	for (const char *name : refused) {
		if (p_function == StringName(name)) {
			return true;
		}
	}
	return false;
}

bool HtmlView::sandbox_allows_function(const StringName &p_function, String &r_reason) const {
	if (!limits.sandbox || !sandbox_function_refused(p_function)) {
		return true;
	}
	r_reason = vformat("a sandboxed page may not call %s(): it finds or makes objects, or changes what the game draws at random. Put what the page needs on its model.", String(p_function));
	return false;
}

// An Object that went in as an argument: what a sandboxed page may hand on is its own, or the game's.
bool HtmlView::_sandbox_object_arg_ok(const Variant &p_value, int p_depth, String &r_what) const {
	switch (p_value.get_type()) {
		case Variant::OBJECT: {
			Object *o = p_value.get_validated_object();
			if (!o || Object::cast_to<HtmlEvent>(o) || Object::cast_to<HtmlElement>(o) || o->get_script_instance() || _sandbox_object_listed(o)) {
				return true;
			}
			r_what = vformat("a %s, an engine object with no script of the game's", o->get_class());
			return false;
		}
		case Variant::ARRAY: {
			if (p_depth >= 3) {
				return true;
			}
			const Array a = p_value;
			if (a.is_typed() && int(a.get_typed_builtin()) != int(Variant::OBJECT) && int(a.get_typed_builtin()) != int(Variant::NIL)) {
				return true;
			}
			for (int i = 0; i < a.size(); i++) {
				if (!_sandbox_object_arg_ok(a[i], p_depth + 1, r_what)) {
					return false;
				}
			}
			return true;
		}
		case Variant::DICTIONARY: {
			if (p_depth >= 3) {
				return true;
			}
			const Dictionary d = p_value;
			for (const Variant &key : d.get_key_list()) {
				if (!_sandbox_object_arg_ok(key, p_depth + 1, r_what) || !_sandbox_object_arg_ok(d[key], p_depth + 1, r_what)) {
					return false;
				}
			}
			return true;
		}
		default:
			return true;
	}
}

bool HtmlView::_sandbox_object_listed(Object *p_object) const {
	for (const String &entry : limits.sandbox_allowed_calls) {
		const int dot = entry.find_char('.');
		Variant global;
		if (ViewBindings::get_global(StringName(dot < 0 ? entry : entry.substr(0, dot)), global) && global.get_validated_object() == p_object) {
			return true;
		}
	}
	return false;
}

// An entry is "Name" (every method of the autoload or singleton Name) or "Name.method". The object is looked up now, so an autoload
// that is not in the tree (outside the running game) is never listed, and a node of the same name elsewhere is not it.
bool HtmlView::_sandbox_call_listed(Object *p_object, const StringName &p_method) const {
	for (const String &entry : limits.sandbox_allowed_calls) {
		const int dot = entry.find_char('.');
		if (dot >= 0 && entry.substr(dot + 1) != String(p_method)) {
			continue;
		}
		Variant global;
		if (ViewBindings::get_global(StringName(dot < 0 ? entry : entry.substr(0, dot)), global) && global.get_validated_object() == p_object) {
			return true;
		}
	}
	return false;
}

bool HtmlView::sandbox_lists_global(const StringName &p_name) const {
	const String name = p_name;
	for (const String &entry : limits.sandbox_allowed_calls) {
		if (entry == name || entry.begins_with(name + ".")) {
			return true;
		}
	}
	return false;
}

void HtmlView::sandbox_blocked(const String &p_key, const String &p_text) {
	gate.blocked_once("sandbox:" + p_key, "HtmlView: " + p_text);
}

Ref<CssStyleSheet> HtmlView::_load_sheet_file(const String &p_path) {
	if (!limits.sandbox) {
		return ResourceLoader::load(p_path, "CssStyleSheet");
	}
	// A sandboxed page gets the text of a .css file and nothing else: a .tres named as a style sheet is a resource that can carry a script.
	if (!gate.allows_file_kind(ResourceGate::FILE_STYLE, p_path) || !FileAccess::exists(p_path)) {
		return Ref<CssStyleSheet>();
	}
	Error err = OK;
	const String text = FileAccess::get_file_as_string(p_path, &err);
	if (err != OK) {
		return Ref<CssStyleSheet>();
	}
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_path_cache(p_path); // its @imports and url()s are relative to the file; the cache is not touched
	sheet->set_limits(limits);
	sheet->set_source(text);
	return sheet;
}

void HtmlView::set_allowed_roots(const PackedStringArray &p_roots) {
	limits.allowed_roots.clear();
	for (const String &r : p_roots) {
		limits.allowed_roots.push_back(ResourceGate::normalise_root(r));
	}
	_limits_changed();
}

void HtmlView::set_sandbox_file_types(const PackedStringArray &p_types) {
	Vector<String> types;
	for (const String &t : p_types) {
		types.push_back(t);
	}
	limits.sandbox_file_types = Limits::normalise_file_types(types);
	_limits_changed();
}

PackedStringArray HtmlView::get_sandbox_file_types() const {
	PackedStringArray types;
	for (const String &t : limits.sandbox_file_types) {
		types.push_back(t);
	}
	return types;
}

void HtmlView::set_sandbox_allowed_calls(const PackedStringArray &p_calls) {
	limits.sandbox_allowed_calls.clear();
	for (const String &c : p_calls) {
		const String entry = c.strip_edges();
		if (!entry.is_empty() && !limits.sandbox_allowed_calls.has(entry)) {
			limits.sandbox_allowed_calls.push_back(entry);
		}
	}
	_limits_changed();
}

PackedStringArray HtmlView::get_sandbox_allowed_calls() const {
	PackedStringArray calls;
	for (const String &c : limits.sandbox_allowed_calls) {
		calls.push_back(c);
	}
	return calls;
}

PackedStringArray HtmlView::get_allowed_roots() const {
	PackedStringArray roots;
	for (const String &r : limits.allowed_roots) {
		roots.push_back(r);
	}
	return roots;
}

// ---- The time budget ----

// Whether _update() has nothing to do because the last one ran over its budget and nothing has changed since.
bool HtmlView::_update_blocked(bool p_force) {
	if (!update_suspended) {
		return false;
	}
	if (p_force || dom.get_version() != suspended_version || get_size() != suspended_size || sheets_dirty) {
		update_suspended = false;
		return false;
	}
	animating = false;
	update_queued = false;
	return true;
}

// An update ran out of time: the page stays as it was last drawn (the painter is untouched), and nothing runs again until the
// document, a sheet or the size changes. The layout tree goes, because the half-styled state it pointed into is gone.
void HtmlView::_suspend_update(const char *p_stage) {
	UpdateBudget::end();
	if (!warned_budget) {
		warned_budget = true;
		report_problem(HtmlConsole::LEVEL_WARNING, String(), 0, 0, INVALID_NODE, String(), vformat("the %s stage took longer than %d ms (html_ui/limits/update_budget_ms), so the page stays as it was last drawn until it changes.", p_stage, limits.update_budget_ms), "Look for a very large list, a very deep selector chain or a heavy filter; HtmlView.get_update_timings() says which stage is slow.");
	}
	layout_tree.clear();
	cull_cache.invalidate();
	if (measure) {
		measure->tree.clear();
	}
	style_full = true;
	layout_forced = true;
	paint_forced = true;
	animating = false;
	update_queued = false;
	update_suspended = true;
	suspended_version = dom.get_version();
	suspended_size = get_size();
	seen_version = UINT64_MAX;
	updating = false;
}

// ---- @import and the sheet list ----

static bool _is_remote_href(const String &p_href) {
	return p_href.begins_with("http:") || p_href.begins_with("https:") || p_href.begins_with("data:") || p_href.begins_with("//");
}

String HtmlView::_resolve_sheet_path(const String &p_href, const String &p_from_path) const {
	if (p_href.contains("://") || p_href.begins_with("/")) {
		return p_href;
	}
	const String from = p_from_path.is_empty() ? _document_path() : p_from_path;
	if (from.is_empty()) {
		return p_href;
	}
	return from.get_base_dir().path_join(p_href).simplify_path();
}

// The most sheets the @imports of all of a view's sheets may load in one build of its style sheets.
static constexpr int MAX_IMPORTED_SHEETS = 256;

// Adds a sheet to the cascade after the sheets it @imports (which come first, so the importing sheet wins ties), within
// max_import_depth and without going round in circles.
// An import into a layer (`@import url(x.css) layer(a)`) puts all of the imported rules in that layer, inside the importing sheet's own;
// the layers an importing sheet names before its first @import (`@layer a, b;`) are declared before the imported rules, so they keep
// their place in the order.
void HtmlView::_add_sheet_entry(const Ref<CssStyleSheet> &p_sheet, int &r_order, int p_import_depth, bool p_in_layer, const String &p_layer, Vector<String> &r_import_stack, const Vector<const HtmlUI::CssRule *> &p_import_rules) {
	if (p_sheet.is_null()) {
		return;
	}
	const CssStyleSheetData &sheet_data = p_sheet->get_data();
	if (limits.max_stylesheet_bytes > 0 && sheet_data.source.length() > limits.max_stylesheet_bytes) {
		gate.warn_once("sheet_bytes:" + sheet_data.source_path, vformat("HtmlView: a stylesheet%s is larger than max_stylesheet_bytes (%d); it is not used.", sheet_data.source_path.is_empty() ? String() : " ('" + sheet_data.source_path + "')", limits.max_stylesheet_bytes));
		return;
	}
	if (limits.max_style_rules > 0 && sheet_data.rules.size() > limits.max_style_rules) {
		gate.warn_once("sheet_rules:" + sheet_data.source_path, vformat("HtmlView: a stylesheet%s has more than max_style_rules (%d) rules; it is not used.", sheet_data.source_path.is_empty() ? String() : " ('" + sheet_data.source_path + "')", limits.max_style_rules));
		return;
	}
	const uint32_t first_entry = sheet_entries.size();
	Vector<String> declared;
	bool seen_import = false;
	for (const int top : sheet_data.top_level) {
		const CssRule &rule = sheet_data.rules[top];
		if (rule.type == CSS_RULE_IMPORT) {
			seen_import = true;
		} else if (rule.type == CSS_RULE_LAYER && !rule.at().layer_names.is_empty() && !seen_import) {
			for (const String &name : rule.at().layer_names) {
				declared.push_back(p_in_layer && !p_layer.is_empty() ? p_layer + "." + name : name);
			}
		}
	}
	for (const int top : sheet_data.top_level) {
		const CssRule &rule = sheet_data.rules[top];
		if (rule.type != CSS_RULE_IMPORT || rule.at().name.strip_edges().is_empty() || _is_remote_href(rule.at().name)) {
			continue;
		}
		if (p_import_depth >= limits.max_import_depth) {
			gate.warn_once("import_depth", vformat("HtmlView: @import goes more than max_import_depth (%d) levels deep; '%s' and the imports below it are skipped.", limits.max_import_depth, rule.at().name));
			continue;
		}
		if (import_sheets.size() >= MAX_IMPORTED_SHEETS) {
			// Depth alone does not bound it: ten sheets that each import the same ten, eight levels down, is 10^8 loads.
			gate.warn_once("import_count", vformat("HtmlView: the page's stylesheets @import more than %d sheets in all; '%s' and the imports after it are skipped.", MAX_IMPORTED_SHEETS, rule.at().name));
			break;
		}
		const String path = _resolve_sheet_path(rule.at().name.strip_edges(), sheet_data.source_path);
		if (!limits.sandbox && HtmlMods::is_confined_path(path)) {
			gate.warn_once("mod:" + path, vformat("HtmlView: @import '%s' belongs to a mod without the FULL policy, whose style sheets go only into a view with sandbox on.", path));
			continue;
		}
		if (!gate.allows_path(path)) {
			gate.warn_once("path:" + path, vformat("HtmlView: @import '%s' is outside the folders this page may read (html_ui/security/allowed_roots). Move the file into an allowed folder, or add its folder to that setting.", path));
			continue;
		}
		if (r_import_stack.has(path)) {
			gate.warn_once("import_cycle:" + path, vformat("HtmlView: @import '%s' imports itself, directly or through another sheet; the repeat is skipped.", path));
			continue;
		}
		const Dictionary import_at = _locate(&sheet_data, MAX(rule.span.begin, 0));
		const String import_subject = vformat("@import '%s'", rule.at().name.strip_edges());
		if (!FileAccess::exists(path) && !ResourceLoader::exists(path)) {
			report_problem(HtmlConsole::LEVEL_ERROR, import_at["file"], import_at["line"], import_at["column"], INVALID_NODE, import_subject, vformat("the style sheet '%s' does not exist, so its rules are missing.", path), "Check the path: an @import is relative to the style sheet that has it.");
			continue;
		}
		Ref<CssStyleSheet> imported = _load_sheet_file(path);
		if (imported.is_null()) {
			report_problem(HtmlConsole::LEVEL_ERROR, import_at["file"], import_at["line"], import_at["column"], INVALID_NODE, import_subject, vformat("the style sheet '%s' could not be loaded, so its rules are missing.", path), "Check that it is a plain .css file that Godot can read.");
			continue;
		}
		_connect_sheet(imported);
		import_sheets.push_back(imported);
		r_import_stack.push_back(path);
		bool layered = p_in_layer;
		String layer = p_layer;
		if (rule.at().import_has_layer) {
			layered = true;
			layer = rule.at().import_layer.is_empty() ? String() : (p_in_layer && !p_layer.is_empty() ? p_layer + "." + rule.at().import_layer : rule.at().import_layer);
		}
		Vector<const HtmlUI::CssRule *> import_rules = p_import_rules;
		import_rules.push_back(&rule);
		_add_sheet_entry(imported, r_order, p_import_depth + 1, layered, layer, r_import_stack, import_rules);
		r_import_stack.resize(r_import_stack.size() - 1);
	}
	StyleSheetEntry e;
	e.sheet = &sheet_data;
	e.owner = p_sheet->get_data_owner();
	e.origin = ORIGIN_AUTHOR;
	e.order = r_order++;
	e.in_layer = p_in_layer;
	e.layer = p_layer;
	e.import_rules = p_import_rules;
	sheet_entries.push_back(e);
	if (p_sheet->confine_tag != StringName()) {
		for (uint32_t i = first_entry; i < sheet_entries.size(); i++) {
			sheet_entries.write[i].confine_tag = p_sheet->confine_tag; // and what it @imports
			sheet_entries.write[i].confine_tags = p_sheet->confine_tags;
		}
	}
	if (seen_import && !declared.is_empty()) {
		sheet_entries.write[first_entry].declare_layers.append_array(declared);
	}
}

// ---- Script API ----

void HtmlView::_bind_limits_methods() {
#define BIND_LIMIT(m_name) \
	ClassDB::bind_method(D_METHOD("set_" #m_name, "value"), &HtmlView::set_##m_name); \
	ClassDB::bind_method(D_METHOD("get_" #m_name), &HtmlView::get_##m_name); \
	ADD_PROPERTY(PropertyInfo(Variant::INT, #m_name, PROPERTY_HINT_RANGE, "0,2147483647,1"), "set_" #m_name, "get_" #m_name);
	ADD_GROUP("Limits", "");
	BIND_LIMIT(max_dom_nodes)
	BIND_LIMIT(max_dom_depth)
	BIND_LIMIT(max_stylesheet_bytes)
	BIND_LIMIT(max_style_rules)
	BIND_LIMIT(max_selector_complexity)
	BIND_LIMIT(max_import_depth)
	BIND_LIMIT(max_image_dimension)
	BIND_LIMIT(max_image_pixels)
	BIND_LIMIT(max_images)
	BIND_LIMIT(max_animations)
	BIND_LIMIT(max_svg_cache_bytes)
	BIND_LIMIT(max_iframe_depth)
	BIND_LIMIT(update_budget_ms)
#undef BIND_LIMIT
	ClassDB::bind_method(D_METHOD("set_sandbox", "enabled"), &HtmlView::set_sandbox);
	ClassDB::bind_method(D_METHOD("is_sandbox"), &HtmlView::get_sandbox);
	ClassDB::bind_method(D_METHOD("set_allowed_roots", "roots"), &HtmlView::set_allowed_roots);
	ClassDB::bind_method(D_METHOD("get_allowed_roots"), &HtmlView::get_allowed_roots);
	ClassDB::bind_method(D_METHOD("set_sandbox_file_types", "types"), &HtmlView::set_sandbox_file_types);
	ClassDB::bind_method(D_METHOD("get_sandbox_file_types"), &HtmlView::get_sandbox_file_types);
	ClassDB::bind_method(D_METHOD("set_sandbox_allowed_calls", "calls"), &HtmlView::set_sandbox_allowed_calls);
	ClassDB::bind_method(D_METHOD("get_sandbox_allowed_calls"), &HtmlView::get_sandbox_allowed_calls);
	ClassDB::bind_method(D_METHOD("is_update_suspended"), &HtmlView::is_update_suspended);
	ADD_GROUP("Sandbox", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "sandbox"), "set_sandbox", "is_sandbox");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "allowed_roots"), "set_allowed_roots", "get_allowed_roots");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "sandbox_file_types"), "set_sandbox_file_types", "get_sandbox_file_types");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "sandbox_allowed_calls"), "set_sandbox_allowed_calls", "get_sandbox_allowed_calls");
	ADD_GROUP("", "");
}
