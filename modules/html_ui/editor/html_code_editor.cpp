/**************************************************************************/
/*  html_code_editor.cpp                                                  */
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

#include "html_code_editor.h"

#include "html_code_colors.h"
#include "html_code_completion.h"
#include "html_code_snippets.h"
#include "html_code_problems.h"
#include "html_code_hover.h"
#include "html_code_navigation.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/code_edit.h"

using namespace HtmlUI;

// ---- Highlighter ----

PackedStringArray HtmlCodeHighlighter::_get_supported_languages() const {
	return PackedStringArray{ "html", "htm", "css" };
}

Ref<EditorSyntaxHighlighter> HtmlCodeHighlighter::_create() const {
	Ref<HtmlCodeHighlighter> highlighter;
	highlighter.instantiate();
	return highlighter;
}

HtmlCodeEditor *HtmlCodeHighlighter::_get_code_editor() const {
	CodeEdit *code_edit = Object::cast_to<CodeEdit>(get_text_edit());
	return code_edit ? HtmlCodeEditor::get_for(code_edit) : nullptr;
}

void HtmlCodeHighlighter::load_colors() {
	// Without editor settings (a test, a tool) the dark theme's colours stand.
	EditorSettings *settings = EditorSettings::get_singleton();
	const auto get = [&](const String &p_name, const Color &p_fallback) {
		return settings && settings->has_setting(p_name) ? Color(settings->get(p_name)) : p_fallback;
	};
	const String h = "text_editor/theme/highlighting/";
	text_color = get(h + "text_color", Color(0.8, 0.81, 0.82));
	const Color symbol = get(h + "symbol_color", Color(0.67, 0.79, 1));
	const Color keyword = get(h + "keyword_color", Color(1, 0.44, 0.52));
	const Color control = get(h + "control_flow_keyword_color", Color(1, 0.55, 0.8));
	const Color comment = get(h + "comment_color", Color(0.8, 0.81, 0.82, 0.5));
	const Color doc_comment = get(h + "doc_comment_color", Color(0.6, 0.7, 0.8, 0.8));
	const Color string = get(h + "string_color", Color(1, 0.93, 0.63));
	const Color number = get(h + "number_color", Color(0.63, 1, 0.88));
	const Color function = get(h + "function_color", Color(0.34, 0.7, 1));
	const Color member = get(h + "html/property_color", Color(0.42, 0.71, 1));
	const Color user_type = get(h + "user_type_color", Color(0.78, 1, 0.93));
	const Color error = get(h + "error_underline_color", Color(1, 0, 0));
	const Color binding = get(h + "html/binding_color", Color(0.25, 0.88, 0.75));
	const Color class_color = get(h + "html/class_color", Color(1, 0.71, 0.33));
	const Color id_color = get(h + "html/id_color", Color(0.95, 0.82, 0.4));
	const Color pseudo = get(h + "html/pseudo_color", Color(0.85, 0.62, 1));
	const Color custom = get(h + "html/custom_property_color", Color(0.72, 0.64, 1));

	for (int i = 0; i < TOKEN_KIND_COUNT; i++) {
		colors[i] = text_color;
	}
	colors[TOKEN_HTML_COMMENT] = comment;
	colors[TOKEN_HTML_DIRECTIVE] = doc_comment;
	colors[TOKEN_HTML_TAG_PUNCT] = symbol;
	colors[TOKEN_HTML_TAG_NAME] = keyword;
	colors[TOKEN_HTML_ATTRIBUTE_NAME] = member;
	colors[TOKEN_HTML_BIND_NAME] = binding;
	colors[TOKEN_HTML_ON_NAME] = binding;
	colors[TOKEN_HTML_ATTRIBUTE_EQ] = symbol;
	colors[TOKEN_HTML_ATTRIBUTE_VALUE] = string;
	colors[TOKEN_HTML_CLASS_NAME] = class_color;

	colors[TOKEN_CSS_COMMENT] = comment;
	colors[TOKEN_CSS_AT_KEYWORD] = control;
	colors[TOKEN_CSS_AT_NAME] = user_type;
	colors[TOKEN_CSS_SELECTOR_TAG] = keyword;
	colors[TOKEN_CSS_SELECTOR_CLASS] = class_color;
	colors[TOKEN_CSS_SELECTOR_ID] = id_color;
	colors[TOKEN_CSS_SELECTOR_PSEUDO] = pseudo;
	colors[TOKEN_CSS_SELECTOR_ATTRIBUTE] = member;
	colors[TOKEN_CSS_SELECTOR_COMBINATOR] = symbol;
	colors[TOKEN_CSS_SELECTOR_NESTING] = symbol;
	colors[TOKEN_CSS_KEYFRAME_SELECTOR] = number;
	colors[TOKEN_CSS_PROPERTY] = member;
	colors[TOKEN_CSS_CUSTOM_PROPERTY] = custom;
	colors[TOKEN_CSS_VAR_NAME] = custom;
	colors[TOKEN_CSS_VALUE_NUMBER] = number;
	colors[TOKEN_CSS_VALUE_STRING] = string;
	colors[TOKEN_CSS_VALUE_COLOR] = number;
	colors[TOKEN_CSS_VALUE_URL] = string;
	colors[TOKEN_CSS_VALUE_FUNCTION] = function;
	colors[TOKEN_CSS_OPERATOR] = symbol;
	colors[TOKEN_CSS_IMPORTANT] = keyword;
	colors[TOKEN_CSS_PUNCT] = symbol;
	colors[TOKEN_CSS_INVALID] = error;

	colors[TOKEN_EXPR_KEYWORD] = keyword;
	colors[TOKEN_EXPR_NUMBER] = number;
	colors[TOKEN_EXPR_STRING] = string;
	colors[TOKEN_EXPR_OPERATOR] = symbol;
	colors[TOKEN_EXPR_PUNCT] = symbol;
	colors[TOKEN_EXPR_DELIMITER] = binding;
}

void HtmlCodeHighlighter::_update_cache() {
	load_colors();
	CodeEdit *code_edit = Object::cast_to<CodeEdit>(get_text_edit());
	if (code_edit) {
		HtmlCodeEditor::ensure_for_highlighter(code_edit, this);
	}
}

Dictionary HtmlCodeHighlighter::_get_line_syntax_highlighting_impl(int p_line) {
	Dictionary result;
	HtmlCodeEditor *editor = _get_code_editor();
	if (!editor || !editor->is_active()) {
		return result;
	}
	const Ref<LangDocument> document = editor->get_document();
	const int doc_line = editor->get_document_line(p_line);
	if (document.is_null() || doc_line < 0 || doc_line >= document->get_lines().get_line_count()) {
		return result;
	}
	const LineIndex &lines = document->get_lines();
	const int line_start = lines.get_line_start(doc_line);
	const int line_end = lines.get_line_end(doc_line, document->get_text());

	Vector<LangToken> tokens;
	document->get_tokens_in(LangRange(line_start, line_end), tokens);
	Dictionary first;
	first["color"] = text_color;
	result[0] = first;
	Color last = text_color;
	for (const LangToken &t : tokens) {
		const int column = MAX(t.begin - line_start, 0);
		const Color color = colors[t.kind];
		if (color == last) {
			continue;
		}
		Dictionary entry;
		entry["color"] = color;
		result[column] = entry;
		last = color;
	}
	return result;
}

// ---- The editor behaviour ----

HtmlCodeEditor::HtmlCodeEditor() {
	set_name("HtmlCodeEditor");
}

HtmlCodeEditor::~HtmlCodeEditor() {
	_wait_for_job();
}

void HtmlCodeEditor::_bind_methods() {
	ADD_SIGNAL(MethodInfo("document_changed"));
}

void HtmlCodeEditor::register_with_editor() {
	HtmlCodeHover::register_shortcut();
	ED_SHORTCUT_ARRAY("html_ui/jump_to_matching", TTRC("Jump to Matching Bracket or Tag"), { int32_t(KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::SHIFT | Key::M), int32_t(KeyModifierMask::CMD_OR_CTRL | Key::BRACKETRIGHT) });
	ED_SHORTCUT("html_ui/wrap_with_abbreviation", TTRC("Wrap with Abbreviation"), KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::ALT | Key::J);
	ED_SHORTCUT("html_ui/insert_live_template", TTRC("Insert Live Template"), KeyModifierMask::CMD_OR_CTRL | Key::J);
	HtmlCodeSnippets::register_with_editor();
	HtmlCodeNavigation::register_shortcuts();
	if (ScriptEditor::get_singleton()) {
		Ref<HtmlCodeHighlighter> highlighter;
		highlighter.instantiate();
		ScriptEditor::get_singleton()->register_syntax_highlighter(highlighter);
	}
}

HtmlCodeEditor *HtmlCodeEditor::get_for(const CodeEdit *p_edit) {
	if (!p_edit) {
		return nullptr;
	}
	for (int i = 0; i < p_edit->get_child_count(true); i++) {
		HtmlCodeEditor *editor = Object::cast_to<HtmlCodeEditor>(p_edit->get_child(i, true));
		if (editor) {
			return editor;
		}
	}
	return nullptr;
}

HtmlCodeEditor *HtmlCodeEditor::attach(CodeEdit *p_edit, const String &p_path, bool p_with_highlighter) {
	ERR_FAIL_NULL_V(p_edit, nullptr);
	HtmlCodeEditor *editor = get_for(p_edit);
	if (!editor) {
		editor = memnew(HtmlCodeEditor);
		p_edit->add_child(editor, false, Node::INTERNAL_MODE_FRONT);
		editor->_attach(p_edit);
	}
	if (!p_path.is_empty()) {
		editor->set_path(p_path);
	}
	if (p_with_highlighter) {
		Ref<HtmlCodeHighlighter> highlighter;
		highlighter.instantiate();
		p_edit->set_syntax_highlighter(highlighter);
		p_edit->set_line_folding_enabled(true);
		p_edit->set_draw_fold_gutter(true);
	}
	return editor;
}

HtmlCodeEditor *HtmlCodeEditor::ensure_for_highlighter(CodeEdit *p_edit, HtmlCodeHighlighter *p_highlighter) {
	if (!p_edit || p_edit->get_syntax_highlighter().ptr() != p_highlighter) {
		return nullptr;
	}
	HtmlCodeEditor *editor = get_for(p_edit);
	if (!editor) {
		editor = memnew(HtmlCodeEditor);
		p_edit->add_child(editor, false, Node::INTERNAL_MODE_FRONT);
		editor->_attach(p_edit);
	}
	if (editor->highlighter_id != p_highlighter->get_instance_id()) {
		editor->highlighter_id = p_highlighter->get_instance_id();
		editor->document.unref();
		editor->line_map.clear();
	}
	editor->request_analysis();
	return editor;
}

void HtmlCodeEditor::_attach(CodeEdit *p_edit) {
	edit = p_edit;
	// The matching is ours: the editor's own highlights brackets in comments and strings, having no idea of either.
	edit->set_highlight_matching_braces_enabled(false);
	edit->set_auto_unindent_closing_brackets(true);
	edit->connect(SceneStringName(text_changed), callable_mp(this, &HtmlCodeEditor::_text_changed));
	edit->connect(SNAME("text_set"), callable_mp(this, &HtmlCodeEditor::_text_set));
	edit->connect(SNAME("lines_edited_from"), callable_mp(this, &HtmlCodeEditor::_lines_edited));
	edit->connect(SNAME("caret_changed"), callable_mp(this, &HtmlCodeEditor::_caret_changed));
	edit->connect(SceneStringName(gui_input), callable_mp(this, &HtmlCodeEditor::_gui_input));
	edit->connect(SceneStringName(draw), callable_mp(this, &HtmlCodeEditor::_draw_overlay));
	completion = HtmlCodeCompletion::attach(this, edit);
	// Emmet, live templates and Wrap with Abbreviation (task 284).
	snippets = HtmlCodeSnippets::attach(this, edit);
	// The colour swatches and pickers (task 276) read this editor's document.
	HtmlCodeColors::attach(this, edit);
	// The problems and their quick fixes (task 278) read it too, and show the colours' contrast warnings with theirs.
	HtmlCodeProblems::attach(this, edit);
	// The hover documentation (task 280) does too.
	HtmlCodeHover::attach(this, edit);
	// Go to declaration, find usages and rename (task 281).
	HtmlCodeNavigation::attach(this, edit);
}

void HtmlCodeEditor::_notification(int p_what) {
	switch (p_what) {
		case EditorSettings::NOTIFICATION_EDITOR_SETTINGS_CHANGED: {
			if (EditorSettings::get_singleton() && EditorSettings::get_singleton()->check_changed_settings_in_group("text_editor")) {
				HtmlCodeHighlighter *highlighter = Object::cast_to<HtmlCodeHighlighter>(ObjectDB::get_instance(highlighter_id));
				if (highlighter) {
					highlighter->load_colors();
					highlighter->clear_highlighting_cache();
					highlighter->emit_changed();
				}
			}
		} break;
	}
}

void HtmlCodeEditor::set_path(const String &p_path) {
	if (explicit_path == p_path) {
		return;
	}
	explicit_path = p_path;
	if (edit) {
		_text_set();
	}
}

String HtmlCodeEditor::get_path() const {
	if (!explicit_path.is_empty()) {
		return explicit_path;
	}
	HtmlCodeHighlighter *highlighter = Object::cast_to<HtmlCodeHighlighter>(ObjectDB::get_instance(highlighter_id));
	if (highlighter) {
		const Ref<Resource> resource = highlighter->_get_edited_resource();
		if (resource.is_valid()) {
			return resource->get_path();
		}
	}
	return String();
}

bool HtmlCodeEditor::is_active() const {
	if (!edit) {
		return false;
	}
	HtmlCodeHighlighter *highlighter = Object::cast_to<HtmlCodeHighlighter>(ObjectDB::get_instance(highlighter_id));
	if (!highlighter || edit->get_syntax_highlighter().ptr() != highlighter) {
		return false;
	}
	const LangFileKind kind = LangDocument::file_kind_for_path(get_path());
	return kind == FILE_HTML || kind == FILE_CSS;
}

// ---- The document ----

bool HtmlCodeEditor::is_document_current() const {
	return document.is_valid() && document_generation == generation && document->get_version() == edit->get_version();
}

int HtmlCodeEditor::get_document_line(int p_line) const {
	if (line_map.is_empty()) {
		return p_line;
	}
	return p_line >= 0 && p_line < line_map.size() ? line_map[p_line] : -1;
}

void HtmlCodeEditor::_job_thunk(void *p_self) {
	HtmlCodeEditor *self = static_cast<HtmlCodeEditor *>(p_self);
	Ref<LangDocument> result = LangDocument::analyse(self->job_path, self->job_text, self->job_version);
	{
		MutexLock lock(self->job_mutex);
		self->job_result = result;
	}
	callable_mp(self, &HtmlCodeEditor::_job_done).call_deferred();
}

void HtmlCodeEditor::_start_job() {
	job_text = edit->get_text();
	job_path = get_path();
	job_version = edit->get_version();
	job_generation = generation;
	job_map.clear();
	task_id = WorkerThreadPool::get_singleton()->add_native_task(&HtmlCodeEditor::_job_thunk, this, false, "HTML and CSS analysis");
}

void HtmlCodeEditor::_wait_for_job() {
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
		task_id = WorkerThreadPool::INVALID_TASK_ID;
	}
}

void HtmlCodeEditor::_job_done() {
	if (task_id == WorkerThreadPool::INVALID_TASK_ID) {
		return;
	}
	_wait_for_job();
	Ref<LangDocument> result;
	{
		MutexLock lock(job_mutex);
		result = job_result;
		job_result.unref();
	}
	if (result.is_valid() && is_active() && (document.is_null() || document_generation <= job_generation)) {
		_adopt(result, job_generation, job_map);
	}
	job_text = String();
	if (is_active() && !is_document_current()) {
		_start_job();
	}
}

void HtmlCodeEditor::_adopt(const Ref<LangDocument> &p_document, uint64_t p_generation, const Vector<int> &p_map) {
	document = p_document;
	document_generation = p_generation;
	line_map = p_map;
	HtmlCodeHighlighter *highlighter = Object::cast_to<HtmlCodeHighlighter>(ObjectDB::get_instance(highlighter_id));
	if (highlighter) {
		highlighter->clear_highlighting_cache();
		highlighter->emit_changed();
	}
	_update_folds();
	_update_match();
	edit->queue_redraw();
	emit_signal(SNAME("document_changed"));
}

Ref<LangDocument> HtmlCodeEditor::get_current_document() {
	if (!is_document_current()) {
		_adopt(LangDocument::analyse(get_path(), edit->get_text(), edit->get_version()), generation, Vector<int>());
	}
	return document;
}

void HtmlCodeEditor::request_analysis() {
	if (!edit || !is_active() || is_document_current()) {
		return;
	}
	if (document.is_null()) {
		get_current_document(); // The first colours are there with the first frame.
	} else if (task_id == WorkerThreadPool::INVALID_TASK_ID) {
		_start_job();
	}
}

void HtmlCodeEditor::_text_changed() {
	if (!is_active()) {
		if (edit->has_custom_fold_regions()) {
			edit->clear_custom_fold_regions();
		}
		return;
	}
	request_analysis();
}

void HtmlCodeEditor::_text_set() {
	generation++;
	line_map.clear();
	if (is_active()) {
		get_current_document();
	}
}

void HtmlCodeEditor::_edit_line_map(Vector<int> &r_map, int p_from, int p_to, int p_line_count) {
	const int delta = p_to - p_from;
	if (delta == 0) {
		return;
	}
	const int before = p_line_count - delta;
	if (r_map.is_empty() && before > 0) {
		r_map.resize(before);
		for (int i = 0; i < before; i++) {
			r_map.write[i] = i;
		}
	}
	if (r_map.size() != before || p_from < 0 || p_to < 0 || p_from >= before) {
		r_map.resize(MAX(p_line_count, 0));
		for (int i = 0; i < r_map.size(); i++) {
			r_map.write[i] = -1;
		}
		return;
	}
	Vector<int> out;
	if (delta > 0) {
		for (int i = 0; i <= p_from; i++) {
			out.push_back(r_map[i]);
		}
		// The new lines are the text typed in between, and the last of them holds what followed it on the old line.
		for (int i = 0; i < delta - 1; i++) {
			out.push_back(-1);
		}
		out.push_back(r_map[p_from]);
		for (int i = p_from + 1; i < before; i++) {
			out.push_back(r_map[i]);
		}
	} else {
		for (int i = 0; i <= p_to; i++) {
			out.push_back(r_map[i]);
		}
		for (int i = p_from + 1; i < before; i++) {
			out.push_back(r_map[i]);
		}
	}
	r_map = out;
}

void HtmlCodeEditor::_lines_edited(int p_from, int p_to) {
	generation++;
	if (document.is_null()) {
		return;
	}
	_edit_line_map(line_map, p_from, p_to, edit->get_line_count());
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		_edit_line_map(job_map, p_from, p_to, edit->get_line_count());
	}
}

void HtmlCodeEditor::_update_folds() {
	if (!is_active() || !is_document_current()) {
		return;
	}
	Vector<Point2i> regions;
	for (const LangFoldRange &r : lang_fold_ranges(**document)) {
		regions.push_back(Point2i(r.start_line, r.end_line));
	}
	edit->set_custom_fold_regions(regions);
}

void HtmlCodeEditor::_caret_changed() {
	_update_match();
}

void HtmlCodeEditor::_update_match() {
	match = LangMatch();
	if (is_active() && is_document_current() && edit->get_caret_count() == 1 && !edit->has_selection()) {
		const int offset = document->get_lines().offset_at(edit->get_caret_line(), edit->get_caret_column(), document->get_text());
		match = lang_find_match(**document, offset);
	}
	edit->queue_redraw();
}

void HtmlCodeEditor::_draw_overlay() {
	if (snippets) {
		snippets->draw_fields();
	}
	if (completion) {
		completion->draw_card();
	}
	if (match.kind == MATCH_NONE || !is_active() || !is_document_current()) {
		return;
	}
	const Color fill_base = edit->get_theme_color(SNAME("word_highlighted_color"), SNAME("CodeEdit"));
	const Color caret = edit->get_theme_color(SNAME("caret_color"), SNAME("CodeEdit"));
	const Color mismatch = edit->get_theme_color(SNAME("brace_mismatch_color"), SNAME("CodeEdit"));
	const bool ok = match.is_matched();
	const Color fill = ok ? Color(caret.r, caret.g, caret.b, MAX(fill_base.a, 0.18)) : Color(mismatch.r, mismatch.g, mismatch.b, 0.35);
	const Color border = ok ? Color(caret.r, caret.g, caret.b, 0.6) : Color(mismatch.r, mismatch.g, mismatch.b, 0.9);
	const LineIndex &lines = document->get_lines();
	const LangRange ranges[2] = { match.from, match.to };
	for (const LangRange &range : ranges) {
		if (!range.is_valid() || range.length() == 0) {
			continue;
		}
		const LangPosition a = lines.position_at(range.begin);
		const LangPosition b = lines.position_at(range.end - 1);
		if (a.line != b.line || a.line >= edit->get_line_count()) {
			continue;
		}
		// TextEdit::get_rect_at_line_column() answers with the glyph before a column once the column is past the first (the text
		// server takes a glyph's end as inside it), so the rect of column c is that of c - 1: column 0 and 1 share their x. The
		// characters of the range are the rects of columns a.column + 1 through b.column + 1 then; when the engine is fixed they
		// are those of a.column through b.column.
		const int line_length = edit->get_line(a.line).length();
		const bool shifted = line_length < 2 || edit->get_rect_at_line_column(a.line, 0).position.x == edit->get_rect_at_line_column(a.line, 1).position.x;
		const Rect2i first = edit->get_rect_at_line_column(a.line, a.column + (shifted ? 1 : 0));
		const Rect2i last = edit->get_rect_at_line_column(b.line, b.column + (shifted ? 1 : 0));
		if (first.position.x < 0 || last.position.x < 0) {
			continue;
		}
		const Rect2 rect(first.position, Size2(last.position.x + last.size.x - first.position.x, first.size.y));
		edit->draw_rect(rect, fill, true);
		edit->draw_rect(rect, border, false, 1.0);
	}
}

// ---- Keys ----

String HtmlCodeEditor::_indent_unit() const {
	return edit->is_indent_using_spaces() ? String(" ").repeat(edit->get_indent_size()) : String("\t");
}

bool HtmlCodeEditor::_get_selection_offsets(const Ref<LangDocument> &p_document, int &r_begin, int &r_end) const {
	const String &text = p_document->get_text();
	const LineIndex &lines = p_document->get_lines();
	if (edit->has_selection()) {
		r_begin = lines.offset_at(edit->get_selection_from_line(), edit->get_selection_from_column(), text);
		r_end = lines.offset_at(edit->get_selection_to_line(), edit->get_selection_to_column(), text);
		return true;
	}
	r_begin = r_end = lines.offset_at(edit->get_caret_line(), edit->get_caret_column(), text);
	return false;
}

void HtmlCodeEditor::_apply_edits(const Ref<LangDocument> &p_document, const Vector<SourceEdit> &p_edits) {
	// Ascending by position, equal positions in the order given; applied from the end so every offset stays true.
	Vector<SourceEdit> sorted;
	for (const SourceEdit &e : p_edits) {
		int at = sorted.size();
		while (at > 0 && sorted[at - 1].begin > e.begin) {
			at--;
		}
		sorted.insert(at, e);
	}
	const LineIndex &lines = p_document->get_lines();
	for (int i = sorted.size() - 1; i >= 0; i--) {
		const SourceEdit &e = sorted[i];
		const LangPosition a = lines.position_at(e.begin);
		const LangPosition b = lines.position_at(e.end);
		if (e.end > e.begin) {
			edit->remove_text(a.line, a.column, b.line, b.column);
		}
		if (!e.replacement.is_empty()) {
			edit->insert_text(e.replacement, a.line, a.column);
		}
	}
}

void HtmlCodeEditor::_set_caret_offsets(int p_selection_origin, int p_caret) {
	const LineIndex lines(edit->get_text());
	const LangPosition caret = lines.position_at(p_caret);
	if (p_selection_origin >= 0 && p_selection_origin != p_caret) {
		const LangPosition origin = lines.position_at(p_selection_origin);
		edit->select(origin.line, origin.column, caret.line, caret.column);
	} else {
		edit->deselect();
		edit->set_caret_line(caret.line, true, true, 0, 0);
		edit->set_caret_column(caret.column, true, 0);
	}
}

void HtmlCodeEditor::_apply_typed(const Ref<LangDocument> &p_document, const LangTyped &p_typed) {
	edit->begin_complex_operation();
	_apply_edits(p_document, p_typed.edits);
	_set_caret_offsets(p_typed.selection_begin, p_typed.caret);
	edit->end_complex_operation();
}

void HtmlCodeEditor::toggle_comment() {
	if (!edit || !is_active() || !edit->is_editable()) {
		return;
	}
	const Ref<LangDocument> doc = get_current_document();
	int begin = 0;
	int end = 0;
	const bool selected = _get_selection_offsets(doc, begin, end);
	const Vector<SourceEdit> edits = lang_toggle_comment(**doc, begin, end);
	if (edits.is_empty()) {
		return;
	}
	edit->begin_complex_operation();
	_apply_edits(doc, edits);
	if (selected) {
		_set_caret_offsets(lang_map_offset(edits, begin, false), lang_map_offset(edits, end, true));
	} else {
		const int caret = lang_map_offset(edits, begin, true);
		_set_caret_offsets(-1, caret);
	}
	edit->end_complex_operation();
}

void HtmlCodeEditor::jump_to_match() {
	if (!edit || !is_active()) {
		return;
	}
	const Ref<LangDocument> doc = get_current_document();
	int begin = 0;
	int end = 0;
	_get_selection_offsets(doc, begin, end);
	const LangMatch m = lang_find_match(**doc, begin);
	if (!m.is_matched()) {
		return;
	}
	int target = m.to.begin;
	if (m.kind == MATCH_BRACKET && m.to.begin > m.from.begin) {
		target = m.to.end;
	}
	_set_caret_offsets(-1, target);
}

bool HtmlCodeEditor::_handle_key(const Ref<InputEventKey> &p_key) {
	if (!is_active() || !edit->is_editable() || edit->get_caret_count() != 1) {
		return false;
	}
	if (completion && completion->handle_key(p_key)) {
		return false; // An open list takes Enter and Tab: they accept an item, they do not start a line.
	}
	if (snippets && snippets->handle_key(p_key)) {
		return true;
	}
	const EditorSettings *settings = EditorSettings::get_singleton();
	if (settings && settings->has_shortcut("script_text_editor/toggle_comment") && settings->is_shortcut("script_text_editor/toggle_comment", p_key)) {
		toggle_comment();
		return true;
	}
	if (settings && settings->has_shortcut("html_ui/jump_to_matching") && settings->is_shortcut("html_ui/jump_to_matching", p_key)) {
		jump_to_match();
		return true;
	}
	if (p_key->is_action("ui_text_newline", true)) {
		if (edit->has_selection()) {
			return false;
		}
		const Ref<LangDocument> doc = get_current_document();
		int begin = 0;
		int end = 0;
		_get_selection_offsets(doc, begin, end);
		const LangTyped typed = lang_enter(**doc, begin, _indent_unit());
		if (!typed.handled) {
			return false;
		}
		_apply_typed(doc, typed);
		return true;
	}
	const char32_t c = p_key->get_unicode();
	if (c < 32 || p_key->is_command_or_control_pressed() || p_key->is_alt_pressed() || p_key->is_meta_pressed()) {
		return false;
	}
	switch (c) {
		case '(':
		case '[':
		case '{':
		case ')':
		case ']':
		case '}':
		case '"':
		case '\'':
		case '>':
		case '/':
		case '=':
			break;
		default:
			return false;
	}
	const Ref<LangDocument> doc = get_current_document();
	int begin = 0;
	int end = 0;
	_get_selection_offsets(doc, begin, end);
	const bool pair = edit->is_auto_brace_completion_enabled();
	const LangTyped typed = lang_type_char(**doc, begin, end, c, pair);
	if (typed.handled) {
		_apply_typed(doc, typed);
		return true;
	}
	// Not ours to pair: the character goes in as it is, without the editor's own brace completion.
	edit->set_auto_brace_completion_enabled(false);
	edit->handle_unicode_input(c);
	edit->set_auto_brace_completion_enabled(pair);
	return true;
}

void HtmlCodeEditor::_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && _handle_key(key)) {
		edit->accept_event();
	}
}
