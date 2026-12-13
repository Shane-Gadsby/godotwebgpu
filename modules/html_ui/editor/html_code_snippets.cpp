/**************************************************************************/
/*  html_code_snippets.cpp                                                */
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

#include "html_code_snippets.h"

#include "editor_html_language.h"
#include "html_code_completion.h"
#include "html_code_editor.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/file_system/editor_paths.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/popup.h"
#include "scene/resources/font.h"

using namespace HtmlUI;

namespace {

bool is_template_char(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == ':' || c == '.' || c == '!';
}

String leading_space(const String &p_line) {
	int i = 0;
	while (i < p_line.length() && (p_line[i] == ' ' || p_line[i] == '\t')) {
		i++;
	}
	return p_line.left(i);
}

struct TemplateCache {
	Vector<LangTemplate> templates;
	String path;
	String editor_path;
	uint64_t modified = UINT64_MAX;
	uint64_t editor_modified = UINT64_MAX;
	String error;
};

TemplateCache &template_cache() {
	static TemplateCache cache;
	return cache;
}

// One file of templates: false and the reason when it exists and does not parse.
bool read_templates_file(const String &p_path, Vector<LangTemplate> &r_user, Vector<String> &r_disabled, String &r_error) {
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return true;
	}
	String error;
	if (!lang_templates_parse_json(FileAccess::get_file_as_string(p_path), r_user, r_disabled, error)) {
		r_user.clear();
		r_disabled.clear();
		r_error += (r_error.is_empty() ? String() : String("; ")) + vformat("%s: %s", p_path, error);
		WARN_PRINT(vformat("Live templates: %s is not read (%s).", p_path, error));
		return false;
	}
	return true;
}

} // namespace

HtmlCodeSnippets::HtmlCodeSnippets() {
	set_name("HtmlCodeSnippets");
}

void HtmlCodeSnippets::_bind_methods() {
}

HtmlCodeSnippets *HtmlCodeSnippets::attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	ERR_FAIL_NULL_V(p_owner, nullptr);
	ERR_FAIL_NULL_V(p_edit, nullptr);
	HtmlCodeSnippets *snippets = memnew(HtmlCodeSnippets);
	snippets->owner = p_owner;
	snippets->edit = p_edit;
	p_edit->add_child(snippets, false, Node::INTERNAL_MODE_FRONT);
	p_edit->connect(SceneStringName(text_changed), callable_mp(snippets, &HtmlCodeSnippets::_on_text_changed));
	p_edit->connect(SNAME("caret_changed"), callable_mp(snippets, &HtmlCodeSnippets::_on_caret_changed));
	return snippets;
}

// ---- The templates ----

String HtmlCodeSnippets::get_templates_path() {
	return ProjectSettings::get_singleton()->get_setting("html_ui/editor/live_templates/path", "res://html_ui_templates.json");
}

String HtmlCodeSnippets::get_templates_error() {
	get_templates();
	return template_cache().error;
}

String HtmlCodeSnippets::get_editor_templates_path() {
	return EditorPaths::get_singleton() ? EditorPaths::get_singleton()->get_config_dir().path_join("html_ui_templates.json") : String();
}

Vector<LangTemplate> HtmlCodeSnippets::get_templates() {
	TemplateCache &cache = template_cache();
	const String path = get_templates_path();
	const String editor_path = get_editor_templates_path();
	const bool exists = !path.is_empty() && FileAccess::exists(path);
	const uint64_t modified = exists ? FileAccess::get_modified_time(path) : 0;
	const bool editor_exists = !editor_path.is_empty() && FileAccess::exists(editor_path);
	const uint64_t editor_modified = editor_exists ? FileAccess::get_modified_time(editor_path) : 0;
	if (cache.modified != UINT64_MAX && cache.modified == modified && cache.path == path && cache.editor_modified == editor_modified && cache.editor_path == editor_path) {
		return cache.templates;
	}
	cache.path = path;
	cache.modified = modified;
	cache.editor_path = editor_path;
	cache.editor_modified = editor_modified;
	cache.error = String();
	Vector<LangTemplate> user;
	Vector<String> disabled;
	read_templates_file(editor_path, user, disabled, cache.error);
	Vector<LangTemplate> project_user;
	Vector<String> project_disabled;
	read_templates_file(path, project_user, project_disabled, cache.error);
	lang_templates_layer(user, disabled, project_user, project_disabled);
	cache.templates = lang_templates_merge(user, disabled);
	return cache.templates;
}

static String ensure_file(const String &p_path) {
	if (p_path.is_empty()) {
		return p_path;
	}
	if (!FileAccess::exists(p_path)) {
		Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
		if (file.is_valid()) {
			file->store_string(lang_templates_to_json(lang_builtin_templates()));
		}
	}
	return p_path;
}

String HtmlCodeSnippets::ensure_templates_file() {
	return ensure_file(get_templates_path());
}

String HtmlCodeSnippets::ensure_editor_templates_file() {
	return ensure_file(get_editor_templates_path());
}

static const char *MENU_TEMPLATES = "Edit HTML UI Live Templates";
static const char *MENU_EDITOR_TEMPLATES = "Edit HTML UI Live Templates for All Projects";

static void open_templates_file(const String &p_path) {
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return;
	}
	if (p_path.begins_with("res://") && EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
	}
	if (EditorInterface::get_singleton()) {
		EditorInterface::get_singleton()->set_main_screen_editor("Script");
	}
	if (ScriptEditor::get_singleton()) {
		ScriptEditor::get_singleton()->open_file(p_path);
	}
}

void HtmlCodeSnippets::edit_templates_file() {
	open_templates_file(ensure_templates_file());
}

void HtmlCodeSnippets::edit_editor_templates_file() {
	open_templates_file(ensure_editor_templates_file());
}

static int emmet_tab_override = -1;

void HtmlCodeSnippets::set_emmet_tab_override(int p_override) {
	emmet_tab_override = p_override;
}

bool HtmlCodeSnippets::is_emmet_tab_enabled() {
	if (emmet_tab_override >= 0) {
		return emmet_tab_override != 0;
	}
	const EditorSettings *editor_settings = EditorSettings::get_singleton();
	return !(editor_settings && editor_settings->has_setting("text_editor/behavior/html/emmet_expand_with_tab") && !bool(editor_settings->get("text_editor/behavior/html/emmet_expand_with_tab")));
}

void HtmlCodeSnippets::register_with_editor() {
	// Behavior > Html: Tab after an Emmet abbreviation expands it (live templates still do, being words chosen on purpose).
	EDITOR_DEF("text_editor/behavior/html/emmet_expand_with_tab", true);
	if (EditorNode::get_singleton()) {
		EditorNode::get_singleton()->add_tool_menu_item(MENU_TEMPLATES, callable_mp_static(&HtmlCodeSnippets::edit_templates_file));
		EditorNode::get_singleton()->add_tool_menu_item(MENU_EDITOR_TEMPLATES, callable_mp_static(&HtmlCodeSnippets::edit_editor_templates_file));
	}
}

// ---- Fields ----

String HtmlCodeSnippets::get_active_text() const {
	if (!in_session || active < 0 || active >= fields.size()) {
		return String();
	}
	const LangRange r = fields[active].ranges[0];
	return edit->get_text().substr(r.begin, r.length());
}

void HtmlCodeSnippets::_end_session() {
	in_session = false;
	active = -1;
	fields.clear();
	session_text = String();
	if (edit) {
		edit->queue_redraw();
	}
}

void HtmlCodeSnippets::_select_offsets(int p_begin, int p_end) {
	const String text = edit->get_text();
	const LineIndex lines(text);
	const LangPosition a = lines.position_at(CLAMP(p_begin, 0, text.length()));
	const LangPosition b = lines.position_at(CLAMP(p_end, 0, text.length()));
	applying = true;
	if (p_begin == p_end) {
		edit->deselect();
		edit->set_caret_line(a.line, false, true, 0, 0);
		edit->set_caret_column(a.column, true, 0);
	} else {
		edit->select(a.line, a.column, b.line, b.column);
	}
	applying = false;
	edit->queue_redraw();
}

void HtmlCodeSnippets::_activate(int p_field) {
	active = CLAMP(p_field, 0, fields.size() - 1);
	const LangRange r = fields[active].ranges[0];
	_select_offsets(r.begin, r.end);
}

void HtmlCodeSnippets::_finish() {
	const int target = exit_offset;
	_end_session();
	_select_offsets(target, target);
}

void HtmlCodeSnippets::_shift_ranges(int p_old_end, int p_delta, int p_skip_field, int p_skip_range) {
	for (int f = 0; f < fields.size(); f++) {
		for (int r = 0; r < fields[f].ranges.size(); r++) {
			if (f == p_skip_field && r == p_skip_range) {
				continue;
			}
			LangRange &range = fields.write[f].ranges.write[r];
			if (range.begin >= p_old_end) {
				range.begin += p_delta;
				range.end += p_delta;
			}
		}
	}
	if (exit_offset >= p_old_end) {
		exit_offset += p_delta;
	}
}

bool HtmlCodeSnippets::_replace_range(int p_field, int p_range, const String &p_text) {
	const LangRange range = fields[p_field].ranges[p_range];
	const String before = edit->get_text();
	const LineIndex lines(before);
	const LangPosition a = lines.position_at(range.begin);
	const LangPosition b = lines.position_at(range.end);
	applying = true;
	edit->begin_complex_operation();
	if (range.end > range.begin) {
		edit->remove_text(a.line, a.column, b.line, b.column);
	}
	if (!p_text.is_empty()) {
		edit->insert_text(p_text, a.line, a.column, false, false);
	}
	edit->end_complex_operation();
	applying = false;
	const int delta = p_text.length() - range.length();
	session_text = edit->get_text();
	session_version = edit->get_version();
	_shift_ranges(range.end, delta, p_field, p_range);
	fields.write[p_field].ranges.write[p_range].end += delta;
	return true;
}

void HtmlCodeSnippets::_sync() {
	if (!in_session || applying || edit->get_version() == session_version) {
		return;
	}
	const String text = edit->get_text();
	const String old_text = session_text;
	const int old_length = old_text.length();
	const int new_length = text.length();
	int p = 0;
	const int common = MIN(old_length, new_length);
	while (p < common && old_text[p] == text[p]) {
		p++;
	}
	int s = 0;
	while (s < common - p && old_text[old_length - 1 - s] == text[new_length - 1 - s]) {
		s++;
	}
	const int old_end = old_length - s;
	const int delta = new_length - old_length;

	// The range the change is in, preferring the field being edited.
	int edited_field = -1;
	int edited_range = -1;
	for (int f = 0; f < fields.size(); f++) {
		for (int r = 0; r < fields[f].ranges.size(); r++) {
			const LangRange range = fields[f].ranges[r];
			if (p >= range.begin && old_end <= range.end && (edited_field < 0 || (f == active && edited_field != active))) {
				edited_field = f;
				edited_range = r;
			}
		}
	}
	if (edited_field < 0) {
		_end_session();
		_close_keystroke();
		return;
	}
	for (int f = 0; f < fields.size(); f++) {
		for (int r = 0; r < fields[f].ranges.size(); r++) {
			if (f == edited_field && r == edited_range) {
				continue;
			}
			const LangRange range = fields[f].ranges[r];
			if (range.begin < old_end && range.end > p && !(range.begin == range.end && (range.begin == p || range.begin == old_end))) {
				_end_session(); // The change reaches into another field.
				_close_keystroke();
				return;
			}
		}
	}
	_shift_ranges(old_end, delta, edited_field, edited_range);
	fields.write[edited_field].ranges.write[edited_range].end += delta;
	active = edited_field;
	session_text = text;
	session_version = edit->get_version();

	// The other places the field is written follow it.
	const LangRange source = fields[edited_field].ranges[edited_range];
	const String value = text.substr(source.begin, source.length());
	for (int r = 0; r < fields[edited_field].ranges.size(); r++) {
		if (r == edited_range) {
			continue;
		}
		const LangRange mirror = fields[edited_field].ranges[r];
		if (session_text.substr(mirror.begin, mirror.length()) != value) {
			_replace_range(edited_field, r, value);
		}
	}
	edit->queue_redraw();
	_close_keystroke();
}

void HtmlCodeSnippets::_open_keystroke() {
	if (keystroke_open || !edit->is_editable()) {
		return;
	}
	keystroke_open = true;
	edit->begin_complex_operation();
	// Two hops: the editor queues its own text_changed while it takes the key, after this call, and the step must outlast it.
	callable_mp(this, &HtmlCodeSnippets::_close_keystroke_later).call_deferred();
}

void HtmlCodeSnippets::_close_keystroke_later() {
	callable_mp(this, &HtmlCodeSnippets::_close_keystroke).call_deferred();
}

void HtmlCodeSnippets::_close_keystroke() {
	if (!keystroke_open) {
		return;
	}
	keystroke_open = false;
	edit->end_complex_operation();
}

void HtmlCodeSnippets::_on_text_changed() {
	_sync();
}

void HtmlCodeSnippets::_on_caret_changed() {
	if (!in_session || applying) {
		return;
	}
	_sync();
	if (!in_session) {
		return;
	}
	const LineIndex lines(session_text);
	const int caret = lines.offset_at(edit->get_caret_line(), edit->get_caret_column(), session_text);
	bool inside = caret == exit_offset;
	for (const Field &f : fields) {
		for (const LangRange &r : f.ranges) {
			inside = inside || r.touches(caret);
		}
	}
	if (!inside) {
		_end_session();
	}
}

// ---- Putting text in ----

void HtmlCodeSnippets::_insert_range(const LangSnippet &p_snippet, int p_begin_line, int p_begin_column, int p_end_line, int p_end_column) {
	_end_session();
	const String indent = leading_space(edit->get_line(p_begin_line));
	const LangSnippet snippet = lang_snippet_reindent(p_snippet, indent, owner->get_indent_unit());
	edit->begin_complex_operation();
	edit->deselect();
	if (p_end_line > p_begin_line || p_end_column > p_begin_column) {
		edit->remove_text(p_begin_line, p_begin_column, p_end_line, p_end_column);
	}
	edit->insert_text(snippet.text, p_begin_line, p_begin_column, false, false);
	edit->end_complex_operation();
	const String text = edit->get_text();
	const LineIndex lines(text);
	const int base = lines.offset_at(p_begin_line, p_begin_column, text);
	fields.clear();
	for (const LangSnippetField &f : snippet.fields) {
		Field field;
		for (const LangRange &r : f.ranges) {
			field.ranges.push_back(LangRange(base + r.begin, base + r.end));
		}
		fields.push_back(field);
	}
	exit_offset = base + snippet.get_exit();
	session_text = text;
	session_version = edit->get_version();
	if (fields.is_empty()) {
		_select_offsets(exit_offset, exit_offset);
		return;
	}
	in_session = true;
	_activate(0);
}

void HtmlCodeSnippets::insert(const LangSnippet &p_snippet, int p_line, int p_begin_column, int p_end_column) {
	_insert_range(p_snippet, p_line, p_begin_column, p_line, p_end_column);
}

bool HtmlCodeSnippets::_expand_at_caret() {
	if (!owner || !owner->is_active() || !edit->is_editable() || edit->has_selection() || edit->get_caret_count() != 1) {
		return false;
	}
	const Ref<LangDocument> doc = owner->get_current_document();
	if (doc.is_null()) {
		return false;
	}
	const String &text = doc->get_text();
	const int offset = doc->get_lines().offset_at(edit->get_caret_line(), edit->get_caret_column(), text);
	const uint32_t bit = lang_template_context_at(**doc, offset);
	// Where no template is offered (the name of an at-rule being typed) only an at-rule abbreviation can still expand.
	const bool at_rule_only = bit == 0;
	if (at_rule_only && !(offset > 0 && offset <= text.length() && doc->get_file_kind() != FILE_UNKNOWN)) {
		return false;
	}
	if (offset < text.length() && is_template_char(text[offset])) {
		return false; // Inside a word.
	}
	int word_begin = offset;
	while (word_begin > 0 && is_template_char(text[word_begin - 1])) {
		word_begin--;
	}
	const String word = text.substr(word_begin, offset - word_begin);
	LangRange range;
	LangSnippet snippet;
	if (!word.is_empty() && !at_rule_only) {
		for (const LangTemplate &t : get_templates()) {
			if ((t.contexts & bit) && t.abbreviation == word) {
				snippet = lang_template_expand(t);
				range = LangRange(word_begin, offset);
				break;
			}
		}
	}
	if (!range.is_valid()) {
		if (!is_emmet_tab_enabled()) {
			return false;
		}
		Ref<ProjectIndexSnapshot> project;
		if (EditorHtmlLanguage::get_singleton()) {
			project = EditorHtmlLanguage::get_singleton()->get_snapshot();
		}
		const LangEmmetMatch match = lang_emmet_find(**doc, offset, project);
		if (!match.found || !(match.syntax || match.known) || (at_rule_only && !match.abbreviation.begins_with("@"))) {
			return false;
		}
		LangEmmetOptions options;
		options.parent_tag = match.parent_tag;
		options.snapshot = project;
		const LangEmmetResult expansion = match.css ? lang_emmet_expand_css(match.abbreviation, options) : lang_emmet_expand_html(match.abbreviation, options);
		if (!expansion.ok) {
			return false;
		}
		snippet = expansion.snippet;
		range = match.range;
	}
	const LangPosition a = doc->get_lines().position_at(range.begin);
	const LangPosition b = doc->get_lines().position_at(range.end);
	_insert_range(snippet, a.line, a.column, b.line, b.column);
	return true;
}

// ---- Keys ----

bool HtmlCodeSnippets::handle_key(const Ref<InputEventKey> &p_key) {
	if (in_session) {
		_sync();
	}
	if (in_session) {
		if (p_key->is_action("ui_text_indent", true)) {
			if (active + 1 < fields.size()) {
				_activate(active + 1);
			} else {
				_finish();
			}
			return true;
		}
		if (p_key->is_action("ui_text_dedent", true)) {
			if (active > 0) {
				_activate(active - 1);
			}
			return true;
		}
		if (p_key->is_action("ui_text_newline", true)) {
			_finish();
			return true;
		}
		if (p_key->is_action("ui_cancel", true)) {
			_end_session();
			return true;
		}
		// A character, Backspace or Delete in a field that has copies: the copies follow inside the same undo step.
		if (active >= 0 && active < fields.size() && fields[active].ranges.size() > 1 && !p_key->is_command_or_control_pressed() && !p_key->is_alt_pressed()) {
			if (p_key->get_unicode() >= 32 || p_key->is_action("ui_text_backspace", true) || p_key->is_action("ui_text_delete", true)) {
				_open_keystroke();
			}
		}
	}
	const EditorSettings *settings = EditorSettings::get_singleton();
	if (settings && settings->has_shortcut("html_ui/wrap_with_abbreviation") && settings->is_shortcut("html_ui/wrap_with_abbreviation", p_key)) {
		open_wrap_prompt();
		return true;
	}
	if (settings && settings->has_shortcut("html_ui/surround_with_live_template") && settings->is_shortcut("html_ui/surround_with_live_template", p_key)) {
		open_surround_prompt();
		return true;
	}
	if (settings && settings->has_shortcut("html_ui/insert_live_template") && settings->is_shortcut("html_ui/insert_live_template", p_key)) {
		if (HtmlCodeCompletion *completion = owner->get_completion()) {
			completion->request_templates();
		}
		return true;
	}
	if (!in_session && p_key->is_action("ui_text_indent", true) && !edit->has_selection()) {
		return _expand_at_caret();
	}
	return false;
}

// ---- Wrap with Abbreviation ----

HtmlCodeSnippets::WrapTarget HtmlCodeSnippets::_get_wrap_target() const {
	WrapTarget t;
	const bool selected = edit->has_selection();
	int l1 = selected ? edit->get_selection_from_line() : edit->get_caret_line();
	int c1 = selected ? edit->get_selection_from_column() : 0;
	int l2 = selected ? edit->get_selection_to_line() : l1;
	int c2 = selected ? edit->get_selection_to_column() : edit->get_line(l1).length();
	if (selected && l2 > l1 && c2 == 0) {
		l2--;
		c2 = edit->get_line(l2).length();
	}
	t.indent = leading_space(edit->get_line(l1));
	if (!selected || l2 > l1) {
		// Whole lines: from the first one's text to the end of the last.
		c1 = t.indent.length();
		c2 = edit->get_line(l2).length();
		Vector<String> lines;
		for (int l = l1; l <= l2; l++) {
			String line = edit->get_line(l);
			if (l == l1) {
				line = line.substr(c1);
			} else if (line.begins_with(t.indent)) {
				line = line.substr(t.indent.length());
			}
			lines.push_back(line);
		}
		t.content = String("\n").join(lines);
	} else {
		t.content = edit->get_line(l1).substr(c1, c2 - c1);
	}
	t.begin_line = l1;
	t.begin_column = c1;
	t.end_line = l2;
	t.end_column = c2;
	return t;
}

LangEmmetResult HtmlCodeSnippets::_expand_wrap(const String &p_abbreviation, const WrapTarget &p_target) {
	LangEmmetOptions options;
	if (EditorHtmlLanguage::get_singleton()) {
		options.snapshot = EditorHtmlLanguage::get_singleton()->get_snapshot();
	}
	const Ref<LangDocument> doc = owner->get_current_document();
	if (doc.is_valid()) {
		const int offset = doc->get_lines().offset_at(p_target.begin_line, p_target.begin_column, doc->get_text());
		const LangPositionInfo info = doc->query_position(offset);
		options.parent_tag = info.tag;
		// In a style sheet (a .css file or a <style> element) the text goes inside a rule instead.
		if (info.region_kind == REGION_CSS_SHEET) {
			return lang_emmet_expand_css(p_abbreviation, options, &p_target.content);
		}
	}
	return lang_emmet_expand_html(p_abbreviation, options, &p_target.content);
}

bool HtmlCodeSnippets::wrap_with_abbreviation(const String &p_abbreviation) {
	if (!owner || !owner->is_active() || !edit->is_editable()) {
		return false;
	}
	const WrapTarget target = _get_wrap_target();
	const LangEmmetResult result = _expand_wrap(p_abbreviation.strip_edges(), target);
	if (!result.ok) {
		return false;
	}
	_insert_range(result.snippet, target.begin_line, target.begin_column, target.end_line, target.end_column);
	return true;
}

void HtmlCodeSnippets::open_wrap_prompt() {
	surround_mode = false;
	_open_prompt();
}

void HtmlCodeSnippets::open_surround_prompt() {
	surround_mode = true;
	_open_prompt();
}

HtmlUI::LangSnippet HtmlCodeSnippets::_surround_snippet(const String &p_abbreviation, const WrapTarget &p_target, bool *r_found) const {
	if (r_found) {
		*r_found = false;
	}
	const Ref<LangDocument> doc = owner->get_current_document();
	uint32_t bit = TEMPLATE_ALL;
	if (doc.is_valid()) {
		bit = lang_template_context_at(**doc, doc->get_lines().offset_at(p_target.begin_line, p_target.begin_column, doc->get_text()));
		if (bit == 0) {
			bit = TEMPLATE_ALL; // The selection is where no template is offered by itself (inside a tag): the choice is the user's.
		}
	}
	for (const LangTemplate &t : get_templates()) {
		if (t.abbreviation == p_abbreviation && (t.contexts & bit) && t.text.contains("$SELECTION$")) {
			if (r_found) {
				*r_found = true;
			}
			return lang_template_expand(t, p_target.content);
		}
	}
	return LangSnippet();
}

bool HtmlCodeSnippets::surround_with_template(const String &p_abbreviation) {
	if (!owner || !owner->is_active() || !edit->is_editable()) {
		return false;
	}
	const WrapTarget target = _get_wrap_target();
	bool found = false;
	const LangSnippet snippet = _surround_snippet(p_abbreviation.strip_edges(), target, &found);
	if (!found) {
		return false;
	}
	_insert_range(snippet, target.begin_line, target.begin_column, target.end_line, target.end_column);
	return true;
}

void HtmlCodeSnippets::_open_prompt() {
	if (!owner || !owner->is_active() || !edit->is_editable()) {
		return;
	}
	if (!wrap_popup) {
		wrap_popup = memnew(PopupPanel);
		VBoxContainer *box = memnew(VBoxContainer);
		wrap_popup->add_child(box);
		wrap_edit = memnew(LineEdit);
		wrap_edit->set_placeholder(TTR("Wrap with abbreviation"));
		wrap_edit->set_custom_minimum_size(Size2(360 * EDSCALE, 0));
		wrap_edit->set_clear_button_enabled(true);
		wrap_edit->connect(SceneStringName(text_changed), callable_mp(this, &HtmlCodeSnippets::_wrap_prompt_changed));
		wrap_edit->connect("text_submitted", callable_mp(this, &HtmlCodeSnippets::_wrap_prompt_submitted));
		box->add_child(wrap_edit);
		wrap_preview = memnew(Label);
		wrap_preview->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
		wrap_preview->set_clip_text(true);
		box->add_child(wrap_preview);
		edit->add_child(wrap_popup);
	}
	wrap_edit->set_placeholder(surround_mode ? TTR("Surround with live template") : TTR("Wrap with abbreviation"));
	wrap_edit->clear();
	wrap_preview->set_text(String());
	Point2i position = edit->get_pos_at_line_column(edit->get_caret_line(), edit->get_caret_column());
	if (position.x < 0) {
		position = Point2i(8, 8);
	}
	position.y += edit->get_line_height();
	wrap_popup->popup(Rect2i(edit->get_screen_position() + position, Size2i()));
	wrap_edit->grab_focus();
}

void HtmlCodeSnippets::_wrap_prompt_changed(const String &p_text) {
	if (p_text.strip_edges().is_empty()) {
		wrap_preview->set_text(String());
		return;
	}
	if (surround_mode) {
		bool found = false;
		const LangSnippet snippet = _surround_snippet(p_text.strip_edges(), _get_wrap_target(), &found);
		wrap_preview->set_text(found ? lang_snippet_preview(snippet, 8) : TTR("No live template with $SELECTION$ of that name"));
		return;
	}
	const LangEmmetResult result = _expand_wrap(p_text.strip_edges(), _get_wrap_target());
	wrap_preview->set_text(result.ok ? lang_snippet_preview(result.snippet, 8) : TTR("Not an abbreviation"));
}

void HtmlCodeSnippets::_wrap_prompt_submitted(const String &p_text) {
	if (wrap_popup) {
		wrap_popup->hide();
	}
	edit->grab_focus();
	if (surround_mode) {
		surround_with_template(p_text);
		return;
	}
	wrap_with_abbreviation(p_text);
}

// ---- Painting ----

void HtmlCodeSnippets::draw_fields() {
	if (!in_session || edit->get_version() != session_version) {
		return;
	}
	const LineIndex lines(session_text);
	const Color accent = edit->get_theme_color(SNAME("caret_color"), SNAME("CodeEdit"));
	const float line_height = edit->get_line_height();
	for (int f = 0; f < fields.size(); f++) {
		for (int r = 0; r < fields[f].ranges.size(); r++) {
			const LangRange range = fields[f].ranges[r];
			const LangPosition a = lines.position_at(range.begin);
			const LangPosition b = lines.position_at(range.end);
			if (a.line != b.line || a.line >= edit->get_line_count()) {
				continue;
			}
			const int length = edit->get_line(a.line).length();
			// TextEdit::get_rect_at_line_column() answers with the glyph before a column once the column is past the first (see
			// HtmlCodeEditor::_draw_overlay): the rect of column c is that of c - 1, so the character at column c is the rect of c + 1.
			const bool shifted = length < 2 || edit->get_rect_at_line_column(a.line, 0).position.x == edit->get_rect_at_line_column(a.line, 1).position.x;
			// The left edge of column c: the character's own rect, or past the last character the right edge of the one before it.
			const auto left_edge = [&](int p_column) -> Rect2 {
				if (p_column >= length) {
					const Rect2i last = edit->get_rect_at_line_column(a.line, length);
					return Rect2(last.position.x + (length > 0 ? last.size.x : 0), last.position.y, 0, last.size.y);
				}
				return Rect2(edit->get_rect_at_line_column(a.line, p_column + (shifted ? 1 : 0)));
			};
			const Rect2 first = left_edge(a.column);
			const Rect2 end = left_edge(b.column);
			if (first.position.x < 0) {
				continue;
			}
			Rect2 rect;
			if (range.length() == 0) {
				rect = Rect2(first.position.x - 1, first.position.y, 2, MAX(first.size.y, line_height));
			} else {
				rect = Rect2(first.position.x, first.position.y, MAX(end.position.x - first.position.x, 2), MAX(first.size.y, line_height));
			}
			const bool is_active = f == active;
			Color fill = accent;
			fill.a = is_active ? (r == 0 ? 0.28 : 0.16) : 0.1;
			edit->draw_rect(rect, fill, true);
			Color border = accent;
			border.a = is_active ? 0.9 : 0.5;
			edit->draw_rect(rect, border, false, 1.0);
		}
	}
}
