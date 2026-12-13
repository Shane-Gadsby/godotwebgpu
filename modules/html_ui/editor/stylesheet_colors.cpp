/**************************************************************************/
/*  stylesheet_colors.cpp                                                 */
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

#include "stylesheet_colors.h"

#include "../language/lang_colors.h"
#include "../style/css_values.h"
#include "editor_html_language.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/translation_server.h"
#include "editor/script/script_editor_plugin.h"
#include "scene/gui/color_picker.h"

using namespace HtmlUI;

EditorStylesheetColors::EditorStylesheetColors() {
}

EditorStylesheetColors::~EditorStylesheetColors() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

void EditorStylesheetColors::create() {
	if (singleton) {
		return;
	}
	// The variables are the language service's: it has to be running (a second call is a no-op).
	EditorHtmlLanguage::create();
	Ref<EditorStylesheetColors> source;
	source.instantiate();
	singleton = source.ptr();
	// The global list keeps it alive (and ColorPicker::clear_global_named_color_sources() lets go of it at shutdown).
	ColorPicker::add_global_named_color_source(source);
	source->set_language(EditorHtmlLanguage::get_singleton());
}

void EditorStylesheetColors::destroy() {
	if (!singleton) {
		return;
	}
	ColorPicker::remove_global_named_color_source(Ref<NamedColorSource>(singleton));
}

void EditorStylesheetColors::_bind_methods() {
	// Any variable or @font-face of the project's style sheets changed (a length, a font, a number too: `changed` is the colours').
	// What the inspector's style sheet links follow.
	ADD_SIGNAL(MethodInfo("variables_changed"));
}

EditorHtmlLanguage *EditorStylesheetColors::_get_language() const {
	return Object::cast_to<EditorHtmlLanguage>(ObjectDB::get_instance(language_id));
}

void EditorStylesheetColors::set_language(EditorHtmlLanguage *p_language) {
	if (EditorHtmlLanguage *old = _get_language()) {
		old->disconnect("index_changed", callable_mp(this, &EditorStylesheetColors::_index_changed));
	}
	language_id = p_language ? p_language->get_instance_id() : ObjectID();
	if (p_language) {
		p_language->connect("index_changed", callable_mp(this, &EditorStylesheetColors::_index_changed));
		// What the service has already: a first scan that finished before this source existed.
		_index_changed();
	}
}

void EditorStylesheetColors::refresh() {
	if (EditorHtmlLanguage *l = _get_language()) {
		l->refresh();
	}
}

void EditorStylesheetColors::scan_files_now(const Vector<String> &p_paths) {
	EditorHtmlLanguage *l = _get_language();
	ERR_FAIL_NULL(l);
	l->scan_files_now(p_paths);
}

void EditorStylesheetColors::scan_files_async(const Vector<String> &p_paths) {
	EditorHtmlLanguage *l = _get_language();
	ERR_FAIL_NULL(l);
	l->scan_files_async(p_paths);
}

bool EditorStylesheetColors::is_scanning() const {
	EditorHtmlLanguage *l = _get_language();
	return l && l->is_scanning();
}

const StylesheetVariableIndex &EditorStylesheetColors::get_index() const {
	static const StylesheetVariableIndex empty;
	return snapshot.is_valid() ? snapshot->get_variable_index() : empty;
}

void EditorStylesheetColors::_index_changed() {
	EditorHtmlLanguage *l = _get_language();
	if (!l) {
		return;
	}
	const Ref<ProjectIndexSnapshot> now = l->get_snapshot();
	if (snapshot.is_valid() && now.is_valid() && snapshot->get_generation() == now->get_generation()) {
		return;
	}
	snapshot = now;
	// The links of properties to variables of other kinds than colours follow these.
	uint32_t signature = 0;
	for (const StylesheetFileScan &file : get_index().get_files()) {
		for (const StylesheetVariable &v : file.variables) {
			signature = hash_murmur3_one_32(v.name.hash(), signature);
			signature = hash_murmur3_one_32(v.value_text.hash(), signature);
			signature = hash_murmur3_one_32(file.path.hash(), signature);
		}
		for (const StylesheetFontFace &f : file.font_faces) {
			signature = hash_murmur3_one_32(f.family.hash(), signature);
			signature = hash_murmur3_one_32(f.url.hash(), signature);
		}
	}
	const bool variables_moved = signature != variables_signature;
	variables_signature = signature;
	// The snapshot changes with every .gd and .html edit: the pickers are told only when the variables they list did.
	const TypedArray<Dictionary> before = groups;
	_rebuild_groups();
	if (!groups.recursive_equal(before, 0)) {
		notify_changed();
	}
	if (variables_moved) {
		emit_signal(SNAME("variables_changed"));
	}
}

String EditorStylesheetColors::get_title() const {
	return TTR("Stylesheet variables");
}

TypedArray<Dictionary> EditorStylesheetColors::get_groups() const {
	return groups;
}

void EditorStylesheetColors::_rebuild_groups() {
	groups = TypedArray<Dictionary>();
	for (const StylesheetFileScan &file : get_index().get_files()) {
		HashMap<String, int> name_count;
		for (const StylesheetVariable &v : file.variables) {
			if (v.is_color) {
				name_count[v.name]++;
			}
		}
		Array colors;
		for (const StylesheetVariable &v : file.variables) {
			if (!v.is_color) {
				continue;
			}
			Dictionary entry;
			entry["name"] = v.name;
			entry["color"] = v.color;
			// The same name declared in several rules of a file (:root and .dark): the selector tells them apart.
			entry["label"] = name_count[v.name] > 1 && !v.selector.is_empty() ? vformat("%s  (%s)", v.name, v.selector) : v.name;
			String hex = StylesheetVariables::color_to_css(v.color);
			String value = v.value_text;
			if (value.to_lower() != hex) {
				value += "\n= " + hex;
			}
			String tooltip = vformat("%s\n%s\n%s:%d", v.name, value, file.path, v.line);
			if (!v.selector.is_empty()) {
				tooltip += "\n" + v.selector;
			}
			entry["tooltip"] = tooltip;
			PackedStringArray actions;
			actions.push_back(TTR("Open File at Rule"));
			entry["actions"] = actions;
			Dictionary meta;
			meta["file"] = file.path;
			meta["line"] = v.line;
			meta["column"] = v.column;
			meta["selector"] = v.selector;
			meta["value"] = v.value_text;
			entry["metadata"] = meta;
			colors.push_back(entry);
		}
		if (colors.is_empty()) {
			continue;
		}
		Dictionary group;
		group["title"] = file.path.begins_with("res://") ? file.path.trim_prefix("res://") : file.path;
		group["tooltip"] = file.path;
		group["colors"] = colors;
		groups.push_back(group);
	}
}

void EditorStylesheetColors::perform_action(const Dictionary &p_entry, const String &p_action) {
	const Dictionary meta = p_entry.get("metadata", Dictionary());
	const String file = meta.get("file", String());
	if (file.is_empty() || !ScriptEditor::get_singleton()) {
		return;
	}
	Ref<Resource> res = ScriptEditor::get_singleton()->open_file(file);
	if (res.is_valid()) {
		ScriptEditor::get_singleton()->edit(res, int(meta.get("line", 1)) - 1, int(meta.get("column", 1)) - 1, true);
	}
}

bool EditorStylesheetColors::value_to_color(const String &p_value, const String &p_file, Color &r_color) {
	CssTokenList tokens;
	css_tokenize(p_value, tokens);
	while (!tokens.is_empty() && (tokens[tokens.size() - 1].type == CSS_TOKEN_EOF || tokens[tokens.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
		tokens.resize(tokens.size() - 1);
	}
	if (singleton && css_has_var(tokens)) {
		CssTokenList substituted;
		if (!singleton->get_index().substitute(tokens, p_file, substituted)) {
			return false;
		}
		tokens = substituted;
	}
	return StylesheetVariables::parse_color(tokens, r_color);
}

String EditorStylesheetColors::color_to_text(const Color &p_color) {
	return StylesheetVariables::color_to_css(p_color);
}

bool EditorStylesheetColors::find_color_in_value(const String &p_property, const String &p_value, const String &p_file, Color &r_color, int &r_begin, int &r_end) {
	int begin = 0;
	int end = p_value.length();
	while (begin < end && p_value[begin] <= ' ') {
		begin++;
	}
	while (end > begin && p_value[end - 1] <= ' ') {
		end--;
	}
	if (begin >= end) {
		return false;
	}
	if (value_to_color(p_value, p_file, r_color)) {
		r_begin = begin;
		r_end = end;
		return true;
	}
	const StylesheetVariableIndex *index = singleton ? &singleton->get_index() : nullptr;
	const Vector<LangColorSpan> spans = lang_find_value_colors(p_property, p_value, p_file, index);
	if (spans.is_empty()) {
		return false;
	}
	int pick = 0;
	for (int i = 0; i < spans.size(); i++) {
		if (spans[i].direct) {
			pick = i;
			break;
		}
	}
	r_color = spans[pick].color;
	r_begin = spans[pick].range.begin;
	r_end = spans[pick].range.end;
	return true;
}

Vector<EditorStylesheetColors::ValueColor> EditorStylesheetColors::find_colors_in_value(const String &p_property, const String &p_value, const String &p_file, int p_max) {
	Vector<ValueColor> out;
	Color whole;
	int begin = 0;
	int end = 0;
	if (find_color_in_value(p_property, p_value, p_file, whole, begin, end)) {
		// The whole value is one colour: that is the swatch (find_color_in_value says so before it looks inside).
		Color all;
		if (value_to_color(p_value, p_file, all)) {
			out.push_back({ all, begin, end });
			return out;
		}
	}
	const StylesheetVariableIndex *index = singleton ? &singleton->get_index() : nullptr;
	for (const LangColorSpan &span : lang_find_value_colors(p_property, p_value, p_file, index)) {
		if (out.size() >= p_max) {
			break;
		}
		out.push_back({ span.color, span.range.begin, span.range.end });
	}
	return out;
}

String EditorStylesheetColors::write_color_in_value(const String &p_value, int p_begin, int p_end, const Color &p_color, const String &p_variable) {
	p_begin = CLAMP(p_begin, 0, p_value.length());
	p_end = CLAMP(p_end, p_begin, p_value.length());
	const String written = p_variable.is_empty() ? lang_format_color(p_color, p_value.substr(p_begin, p_end - p_begin)) : vformat("var(%s)", p_variable);
	return p_value.substr(0, p_begin) + written + p_value.substr(p_end);
}
