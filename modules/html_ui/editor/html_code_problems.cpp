/**************************************************************************/
/*  html_code_problems.cpp                                                */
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

#include "html_code_problems.h"

#include "../theme/theme_stylesheet.h"
#include "editor_html_language.h"
#include "html_code_colors.h"
#include "html_code_editor.h"
#include "html_navigation.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/io/resource.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/char_utils.h"
#include "editor/editor_string_names.h"
#include "editor/gui/code_editor.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/tree.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/texture.h"

using namespace HtmlUI;

HtmlCodeProblems::HtmlCodeProblems() {
	set_name("HtmlCodeProblems");
}

HtmlCodeProblems::~HtmlCodeProblems() {
	_wait_for_job();
}

void HtmlCodeProblems::_bind_methods() {
	// For scripts that drive the editor (tests and the looks of the task).
	ClassDB::bind_method(D_METHOD("get_problem_count"), &HtmlCodeProblems::get_problem_count);
	ClassDB::bind_method(D_METHOD("get_problem_position", "index"), &HtmlCodeProblems::get_problem_position);
	ClassDB::bind_method(D_METHOD("get_problem_rect", "index"), &HtmlCodeProblems::get_problem_rect);
	ClassDB::bind_method(D_METHOD("get_problem_tooltip", "index"), &HtmlCodeProblems::get_problem_tooltip);
	ClassDB::bind_method(D_METHOD("show_quick_fixes"), &HtmlCodeProblems::show_quick_fixes);
	ClassDB::bind_method(D_METHOD("get_gutter_severity", "line"), &HtmlCodeProblems::get_gutter_severity);
	ClassDB::bind_method(D_METHOD("set_list_visible", "visible"), &HtmlCodeProblems::set_list_visible);
	ClassDB::bind_method(D_METHOD("is_list_visible"), &HtmlCodeProblems::is_list_visible);
	ClassDB::bind_method(D_METHOD("get_list"), &HtmlCodeProblems::get_list);
	ClassDB::bind_method(D_METHOD("get_badge"), &HtmlCodeProblems::get_badge);
	ADD_SIGNAL(MethodInfo("problems_changed"));
}

HtmlCodeProblems *HtmlCodeProblems::attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	if (HtmlCodeProblems *existing = get_for(p_edit)) {
		return existing;
	}
	HtmlCodeProblems *problems = memnew(HtmlCodeProblems);
	p_edit->add_child(problems, false, Node::INTERNAL_MODE_FRONT);
	problems->_attach(p_owner, p_edit);
	return problems;
}

HtmlCodeProblems *HtmlCodeProblems::get_for(const CodeEdit *p_edit) {
	if (!p_edit) {
		return nullptr;
	}
	for (int i = 0; i < p_edit->get_child_count(true); i++) {
		HtmlCodeProblems *problems = Object::cast_to<HtmlCodeProblems>(p_edit->get_child(i, true));
		if (problems) {
			return problems;
		}
	}
	return nullptr;
}

void HtmlCodeProblems::_attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	owner = p_owner;
	edit = p_edit;
	owner->connect(SNAME("document_changed"), callable_mp(this, &HtmlCodeProblems::_document_changed));
	edit->connect(SceneStringName(draw), callable_mp(this, &HtmlCodeProblems::_draw_overlay));
	edit->connect(SceneStringName(gui_input), callable_mp(this, &HtmlCodeProblems::_gui_input));
	if (HtmlCodeColors *colors = HtmlCodeColors::get_for(edit)) {
		colors->connect(SNAME("colors_changed"), callable_mp(this, &HtmlCodeProblems::_colors_changed));
	}
	if (EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton()) {
		language->connect(SNAME("index_changed"), callable_mp(this, &HtmlCodeProblems::_index_changed));
	}
	if (owner->get_document().is_valid()) {
		_request();
	}
}

void HtmlCodeProblems::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_EXIT_TREE: {
			if (menu && menu->is_visible()) {
				menu->hide();
			}
		} break;
	}
}

// ---- Finding the problems, off the main thread ----

LangProblemOptions HtmlCodeProblems::_read_options() const {
	LangProblemOptions options;
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings) {
		const auto get = [&](const char *p_name, bool p_default) {
			return settings->has_setting(p_name) ? bool(settings->get_setting(p_name)) : p_default;
		};
		options.unknown_names = get("html_ui/editor/problems/unknown_names", true);
		options.unused_rules = get("html_ui/editor/problems/unused_rules", true);
		options.duplicate_properties = get("html_ui/editor/problems/duplicate_properties", true);
		options.missing_files = get("html_ui/editor/problems/missing_files", true);
	}
	return options;
}

void HtmlCodeProblems::set_project_index(const Ref<ProjectIndex> &p_index) {
	project_index = p_index;
	_request();
}

Ref<ProjectIndexSnapshot> HtmlCodeProblems::_get_snapshot() const {
	if (project_index.is_valid()) {
		return project_index->get_snapshot();
	}
	EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton();
	// A project that has not been scanned yet would report every name unknown.
	if (language && language->has_scanned()) {
		return language->get_snapshot();
	}
	return Ref<ProjectIndexSnapshot>();
}

void HtmlCodeProblems::_job_thunk(void *p_self) {
	HtmlCodeProblems *self = static_cast<HtmlCodeProblems *>(p_self);
	Ref<LangDocument> doc;
	Ref<ProjectIndexSnapshot> snapshot;
	LangProblemOptions options;
	{
		MutexLock lock(self->job_mutex);
		doc = self->job_doc;
		snapshot = self->job_snapshot;
		options = self->job_options;
	}
	Vector<LangDiagnostic> result = lang_find_problems(**doc, snapshot.ptr(), options);
	{
		MutexLock lock(self->job_mutex);
		self->job_result = result;
		self->job_ready = true;
	}
	callable_mp(self, &HtmlCodeProblems::_job_done).call_deferred();
}

void HtmlCodeProblems::_wait_for_job() {
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
		task_id = WorkerThreadPool::INVALID_TASK_ID;
	}
}

void HtmlCodeProblems::_request() {
	if (!owner || !owner->is_active() || owner->get_document().is_null()) {
		return;
	}
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		again = true; // The result will be one change behind: the finished job starts the next one.
		return;
	}
	{
		MutexLock lock(job_mutex);
		job_doc = owner->get_document();
		job_snapshot = _get_snapshot();
		job_options = _read_options();
		job_ready = false;
	}
	again = false;
	task_id = WorkerThreadPool::get_singleton()->add_native_task(&HtmlCodeProblems::_job_thunk, this, false, "HTML and CSS problems");
}

void HtmlCodeProblems::_job_done() {
	if (task_id == WorkerThreadPool::INVALID_TASK_ID) {
		return;
	}
	_wait_for_job();
	Ref<LangDocument> doc;
	Vector<LangDiagnostic> result;
	{
		MutexLock lock(job_mutex);
		doc = job_doc;
		result = job_result;
		job_doc.unref();
		job_snapshot.unref();
		job_result.clear();
		job_ready = false;
	}
	if (owner && owner->is_active()) {
		_adopt(doc, result);
		if (again || owner->get_document() != doc) {
			_request();
		}
	}
	again = false;
}

void HtmlCodeProblems::_adopt(const Ref<LangDocument> &p_doc, const Vector<LangDiagnostic> &p_found) {
	problems_doc = p_doc;
	_watch_sheet();
	found = p_found;
	_rebuild_entries();
}

void HtmlCodeProblems::set_extra_problems(const Vector<LangDiagnostic> &p_problems) {
	extra = p_problems;
	if (problems_doc.is_valid()) {
		_rebuild_entries();
	}
}

void HtmlCodeProblems::_rebuild_entries() {
	entries.clear();
	if (problems_doc.is_null()) {
		return;
	}
	Vector<LangDiagnostic> all = found;
	// The extra ones were made for the editor's document: they are only placed when it is the one the problems are for.
	if (owner && owner->get_document() == problems_doc) {
		for (const LangDiagnostic &d : extra) {
			all.push_back(d);
		}
		for (const LangDiagnostic &d : _theme_sheet_problems(problems_doc)) {
			all.push_back(d);
		}
	}
	struct Less {
		bool operator()(const LangDiagnostic &a, const LangDiagnostic &b) const {
			return a.range.begin != b.range.begin ? a.range.begin < b.range.begin : a.severity < b.severity;
		}
	};
	all.sort_custom<Less>();
	const LineIndex &lines = problems_doc->get_lines();
	for (const LangDiagnostic &d : all) {
		if (!d.range.is_valid()) {
			continue;
		}
		Entry e;
		e.problem = d;
		const LangPosition a = lines.position_at(d.range.begin);
		e.line = a.line;
		e.column = a.column;
		const int last = MAX(d.range.end - 1, d.range.begin);
		const LangPosition b = lines.position_at(last);
		e.end_column = b.line == a.line ? b.column + 1 : MAX(lines.get_line_end(a.line, problems_doc->get_text()) - lines.get_line_start(a.line), a.column + 1);
		entries.push_back(e);
	}
	_update_badge();
	_update_gutter();
	if (list_open) {
		_update_list();
	}
	if (edit) {
		edit->queue_redraw();
	}
	emit_signal(SNAME("problems_changed"));
}

// A .css file that a Theme reads (Theme.stylesheet, the project theme, or an @import of one) is told what that Theme could not make of
// it: a rule it has no theme item for, a gradient no StyleBox draws. The warnings are the Themes' own, as of their last resolve.
Vector<LangDiagnostic> HtmlCodeProblems::_theme_sheet_problems(const Ref<LangDocument> &p_doc) const {
	Vector<LangDiagnostic> result;
	if (p_doc.is_null() || p_doc->get_file_kind() != FILE_CSS || p_doc->get_path().is_empty()) {
		return result;
	}
	HashSet<String> warnings;
	ThemeStylesheet::collect_warnings(warnings);
	const String &text = p_doc->get_text();
	const LineIndex &lines = p_doc->get_lines();
	for (const String &warning : warnings) {
		// "path:line: message", where the path has colons of its own (res://).
		int at = -1;
		int line = 0;
		for (int i = 0; i + 1 < warning.length(); i++) {
			if (warning[i] != ':' || !is_digit(warning[i + 1])) {
				continue;
			}
			int j = i + 1;
			int value = 0;
			while (j < warning.length() && is_digit(warning[j])) {
				value = value * 10 + (warning[j] - '0');
				j++;
			}
			if (j + 1 < warning.length() && warning[j] == ':' && warning[j + 1] == ' ') {
				at = i;
				line = value;
				break;
			}
		}
		if (at <= 0 || line < 1 || warning.substr(0, at) != p_doc->get_path()) {
			continue;
		}
		const int start = lines.get_line_start(line - 1);
		const int end = lines.get_line_end(line - 1, text);
		int begin = start;
		while (begin < end && (text[begin] == ' ' || text[begin] == '\t')) {
			begin++;
		}
		if (end <= begin) {
			continue;
		}
		LangDiagnostic d;
		d.severity = SEVERITY_WARNING;
		d.range = LangRange{ begin, end };
		d.code = "css.theme-sheet";
		d.message = warning.substr(warning.find(": ", at) + 2);
		result.push_back(d);
	}
	return result;
}

// The sheet's own file is a resource when a Theme (or a page) loaded it: its `changed` is the moment the Themes read it again.
void HtmlCodeProblems::_watch_sheet() {
	ObjectID id;
	if (owner && owner->get_document().is_valid() && owner->get_document()->get_file_kind() == FILE_CSS) {
		const String path = owner->get_document()->get_path();
		if (!path.is_empty() && ResourceCache::has(path)) {
			const Ref<Resource> sheet = ResourceCache::get_ref(path);
			if (sheet.is_valid()) {
				id = sheet->get_instance_id();
			}
		}
	}
	if (id == watched_sheet) {
		return;
	}
	const Callable changed = callable_mp(this, &HtmlCodeProblems::_sheet_changed);
	if (Resource *old = Object::cast_to<Resource>(ObjectDB::get_instance(watched_sheet))) {
		old->disconnect_changed(changed);
	}
	watched_sheet = id;
	if (Resource *now = Object::cast_to<Resource>(ObjectDB::get_instance(id))) {
		now->connect_changed(changed, CONNECT_DEFERRED);
	}
}

void HtmlCodeProblems::_sheet_changed() {
	if (problems_doc.is_valid()) {
		_rebuild_entries();
	}
}

void HtmlCodeProblems::_document_changed() {
	if (!owner || !owner->is_active()) {
		if (!entries.is_empty() || problems_doc.is_valid()) {
			problems_doc.unref();
			found.clear();
			entries.clear();
			_update_badge();
			_update_gutter();
			edit->queue_redraw();
		}
		return;
	}
	_request();
}

void HtmlCodeProblems::_colors_changed() {
	if (HtmlCodeColors *colors = HtmlCodeColors::get_for(edit)) {
		set_extra_problems(colors->get_contrast_problems());
	}
}

void HtmlCodeProblems::_index_changed() {
	_request();
}

// ---- Where the problems are in the text ----

bool HtmlCodeProblems::owner_is_current() const {
	return owner && owner->is_document_current() && owner->get_document() == problems_doc;
}

bool HtmlCodeProblems::_entries_usable() const {
	if (!owner || !edit || problems_doc.is_null() || owner->get_document().is_null()) {
		return false;
	}
	// The editor's line map is of its own document: another document of the same number of lines is read through it.
	return problems_doc->get_lines().get_line_count() == owner->get_document()->get_lines().get_line_count();
}

int HtmlCodeProblems::_text_line_of(const Entry &p_entry) const {
	if (!_entries_usable()) {
		return -1;
	}
	for (int l = 0; l < edit->get_line_count(); l++) {
		if (owner->get_document_line(l) == p_entry.line) {
			return l;
		}
	}
	return -1;
}

Point2i HtmlCodeProblems::get_problem_position(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, entries.size(), Point2i(-1, -1));
	const int line = _text_line_of(entries[p_index]);
	return line < 0 ? Point2i(-1, -1) : Point2i(line, entries[p_index].column);
}

bool HtmlCodeProblems::is_problem_shown(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, entries.size(), false);
	const int line = _text_line_of(entries[p_index]);
	return line >= 0 && (owner_is_current() || line != edit->get_caret_line());
}

Rect2 HtmlCodeProblems::get_problem_rect(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, entries.size(), Rect2());
	return entries[p_index].rect;
}

LangDiagnostic HtmlCodeProblems::get_problem(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, entries.size(), LangDiagnostic());
	return entries[p_index].problem;
}

int HtmlCodeProblems::get_problem_count_of(LangSeverity p_severity) const {
	int n = 0;
	for (const Entry &e : entries) {
		n += e.problem.severity == p_severity ? 1 : 0;
	}
	return n;
}

Vector<int> HtmlCodeProblems::_entries_at(int p_text_line, int p_text_column, bool p_touching) const {
	Vector<int> found_at;
	if (!_entries_usable() || p_text_line < 0 || p_text_column < 0) {
		return found_at;
	}
	const int doc_line = owner->get_document_line(p_text_line);
	if (doc_line < 0) {
		return found_at;
	}
	for (int i = 0; i < entries.size(); i++) {
		const Entry &e = entries[i];
		if (e.line != doc_line) {
			continue;
		}
		if (p_text_column >= e.column && (p_text_column < e.end_column || (p_touching && p_text_column <= e.end_column))) {
			found_at.push_back(i);
		}
	}
	return found_at;
}

static bool code_has_fixes(const String &p_code) {
	return p_code != "css.low-contrast" && p_code != "css.theme-sheet" && p_code != "css.syntax" && p_code != "css.invalid-selector" && !p_code.begins_with("html.interpolation") && p_code != "html.unterminated-tag" && p_code != "html.unterminated-attribute";
}

String HtmlCodeProblems::_tooltip_text_for(const Vector<int> &p_entries) const {
	String text;
	bool hint = false;
	for (const int i : p_entries) {
		const LangDiagnostic &d = entries[i].problem;
		text += (text.is_empty() ? "" : "\n") + d.message;
		hint = hint || code_has_fixes(d.code);
	}
	if (hint && !p_entries.is_empty() && !(p_entries.size() == 1 && entries[p_entries[0]].problem.code == "css.low-contrast")) {
		text += "\n" + TTR("Alt+Enter shows the quick fixes.");
	}
	return text;
}

String HtmlCodeProblems::get_problem_tooltip(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, entries.size(), String());
	Vector<int> one;
	one.push_back(p_index);
	return _tooltip_text_for(one);
}

// ---- Painting ----

Color HtmlCodeProblems::_severity_color(LangSeverity p_severity) const {
	const char *names[] = { "error_color", "warning_color", "success_color", "font_disabled_color" };
	const Color fallbacks[] = { Color(1, 0.33, 0.33), Color(1, 0.84, 0.3), Color(0.45, 0.7, 1), Color(0.6, 0.62, 0.66) };
	Color c = fallbacks[p_severity];
	if (p_severity == SEVERITY_INFORMATION) {
		return c;
	}
	if (edit && edit->has_theme_color(names[p_severity], SNAME("Editor"))) {
		c = edit->get_theme_color(names[p_severity], SNAME("Editor"));
	}
	return c;
}

Rect2 HtmlCodeProblems::_char_rect(int p_line, int p_column) const {
	const int line_length = edit->get_line(p_line).length();
	if (p_column < 0 || p_column >= line_length) {
		return Rect2(-1, -1, 0, 0);
	}
	// TextEdit::get_rect_at_line_column() answers one glyph early once the column is past the first one.
	const bool shifted = line_length < 2 || edit->get_rect_at_line_column(p_line, 0).position.x == edit->get_rect_at_line_column(p_line, 1).position.x;
	return Rect2(edit->get_rect_at_line_column(p_line, p_column + (shifted ? 1 : 0)));
}

void HtmlCodeProblems::_draw_overlay() {
	if (!owner || !owner->is_active() || entries.is_empty() || !_entries_usable()) {
		return;
	}
	const bool fresh = owner_is_current();
	const int first = edit->get_first_visible_line();
	const int last = MIN(edit->get_line_count() - 1, edit->get_last_full_visible_line() + 1);
	HashMap<int, int> text_line_of;
	for (int l = first; l <= last; l++) {
		const int dl = owner->get_document_line(l);
		if (dl >= 0 && (fresh || l != edit->get_caret_line())) {
			text_line_of[dl] = l;
		}
	}
	for (Entry &e : entries) {
		e.rect = Rect2();
		HashMap<int, int>::Iterator it = text_line_of.find(e.line);
		if (!it || e.problem.code == "css.low-contrast") {
			continue; // The contrast warnings are underlined by the colour swatches' own code.
		}
		const int line = it->value;
		const int line_length = edit->get_line(line).length();
		if (e.column >= line_length) {
			continue;
		}
		const Rect2 a = _char_rect(line, e.column);
		const Rect2 b = _char_rect(line, MIN(e.end_column, line_length) - 1);
		if (a.position.x < 0 || b.position.x < 0) {
			continue;
		}
		const float x0 = a.position.x;
		const float x1 = MAX(b.position.x + b.size.x, x0 + 4);
		const float y = a.position.y + a.size.y - 1.5f;
		e.rect = Rect2(x0, a.position.y, x1 - x0, a.size.y);
		const Color color = _severity_color(e.problem.severity);
		if (e.problem.severity == SEVERITY_HINT) {
			for (float x = x0; x < x1; x += 4) {
				edit->draw_rect(Rect2(x, y, 2, 1.5f), color);
			}
			continue;
		}
		// A wave: two pixels across, up and down.
		Vector<Vector2> points;
		bool up = false;
		for (float x = x0; x < x1 + 2; x += 2) {
			points.push_back(Vector2(MIN(x, x1), y + (up ? -1.5f : 0.0f)));
			up = !up;
		}
		edit->draw_polyline(points, color, 1.2f);
	}
}

// ---- Mouse, tooltip and the key ----

bool HtmlCodeProblems::_is_quick_fix_key(const Ref<InputEventKey> &p_key) const {
	const EditorSettings *settings = EditorSettings::get_singleton();
	if (settings && settings->has_shortcut("html_ui/quick_fix")) {
		return settings->is_shortcut("html_ui/quick_fix", p_key);
	}
	return (p_key->get_keycode() == Key::ENTER || p_key->get_keycode() == Key::KP_ENTER) && p_key->is_alt_pressed() && !p_key->is_command_or_control_pressed() && !p_key->is_shift_pressed();
}

void HtmlCodeProblems::_gui_input(const Ref<InputEvent> &p_event) {
	if (!owner || !owner->is_active()) {
		return;
	}
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() && _is_quick_fix_key(key)) {
		if (show_quick_fixes()) {
			edit->accept_event();
		}
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		String tip;
		if (!entries.is_empty()) {
			const Point2i at = edit->get_line_column_at_pos(Point2i(motion->get_position()), false, false);
			if (at.x >= 0 && at.y >= 0) {
				tip = _tooltip_text_for(_entries_at(at.y, at.x, false));
			}
		}
		if (tip != hover_tooltip) {
			// Only ever clear what this class set: other editor features put their own text there.
			if (!tip.is_empty() || edit->get_tooltip_text() == hover_tooltip) {
				edit->set_tooltip_text(tip);
			}
			hover_tooltip = tip;
		}
	}
}

// ---- Quick fixes ----

String HtmlCodeProblems::_indent_unit() const {
	return edit->is_indent_using_spaces() ? String(" ").repeat(edit->get_indent_size()) : String("\t");
}

Vector<LangQuickFix> HtmlCodeProblems::get_quick_fixes_at_caret() {
	menu_fixes.clear();
	menu_is_header.clear();
	Vector<LangQuickFix> fixes;
	if (!owner || !owner->is_active() || edit->get_caret_count() != 1) {
		return fixes;
	}
	// Fixes are edits against the text as it is now, so the problems are found again for exactly it.
	const Ref<LangDocument> doc = owner->get_current_document();
	const Ref<ProjectIndexSnapshot> snapshot = _get_snapshot();
	Vector<LangDiagnostic> now = lang_find_problems(**doc, snapshot.ptr(), _read_options());
	for (const LangDiagnostic &d : extra) {
		if (owner->get_document() == doc) {
			now.push_back(d);
		}
	}
	const int offset = doc->get_lines().offset_at(edit->get_caret_line(), edit->get_caret_column(), doc->get_text());
	struct Less {
		bool operator()(const LangDiagnostic &a, const LangDiagnostic &b) const {
			return a.severity != b.severity ? a.severity < b.severity : a.range.begin < b.range.begin;
		}
	};
	now.sort_custom<Less>();
	for (const LangDiagnostic &d : now) {
		if (!d.range.touches(offset)) {
			continue;
		}
		Vector<LangQuickFix> own = lang_quick_fixes(**doc, snapshot.ptr(), d, _indent_unit());
		if (own.is_empty()) {
			continue;
		}
		LangQuickFix header; // The problem the fixes below it are for: no edits.
		header.title = d.message;
		menu_fixes.push_back(header);
		menu_is_header.push_back(true);
		for (const LangQuickFix &f : own) {
			menu_fixes.push_back(f);
			menu_is_header.push_back(false);
			fixes.push_back(f);
		}
	}
	menu_version = doc->get_version();
	return fixes;
}

bool HtmlCodeProblems::show_quick_fixes() {
	if (!edit->is_editable()) {
		return false;
	}
	if (get_quick_fixes_at_caret().is_empty()) {
		return false;
	}
	if (!menu) {
		menu = memnew(PopupMenu);
		menu->set_name("QuickFixMenu");
		menu->connect(SceneStringName(id_pressed), callable_mp(this, &HtmlCodeProblems::_menu_id_pressed));
		add_child(menu, false, Node::INTERNAL_MODE_FRONT);
	}
	menu->clear();
	for (int i = 0; i < menu_fixes.size(); i++) {
		const LangQuickFix &f = menu_fixes[i];
		if (menu_is_header[i]) {
			String title = f.title;
			if (title.length() > 70) {
				title = title.substr(0, 67) + "...";
			}
			menu->add_separator(title);
			continue;
		}
		menu->add_item(f.title, i);
	}
	// The first fix is the one Enter takes.
	for (int i = 0; i < menu->get_item_count(); i++) {
		if (!menu->is_item_separator(i)) {
			menu->set_focused_item(i);
			break;
		}
	}
	const Point2 caret = edit->get_caret_draw_pos();
	const Point2 screen = edit->get_screen_transform().xform(caret);
	menu->reset_size();
	menu->set_position(Point2i(screen) + Point2i(0, edit->get_line_height()));
	menu->popup();
	return true;
}

void HtmlCodeProblems::_menu_id_pressed(int p_id) {
	ERR_FAIL_INDEX(p_id, menu_fixes.size());
	const LangQuickFix fix = menu_fixes[p_id];
	if (menu_is_header[p_id] || (fix.edits.is_empty() && fix.file_edits.is_empty())) {
		return;
	}
	const Ref<LangDocument> doc = owner->get_current_document();
	if (doc->get_version() != menu_version) {
		return; // The text changed under the menu.
	}
	if (!fix.edits.is_empty()) {
		apply_quick_fix(fix, doc);
		edit->grab_focus();
	}
	if (!fix.file_edits.is_empty()) {
		String report;
		const bool ok = HtmlNavigation::apply_file_edits(fix.file_edits, report);
		HtmlNavigation::notify(report, !ok);
	}
}

void HtmlCodeProblems::apply_quick_fix(const LangQuickFix &p_fix, const Ref<LangDocument> &p_doc) {
	ERR_FAIL_COND(p_doc.is_null());
	Vector<SourceEdit> sorted;
	for (const SourceEdit &e : p_fix.edits) {
		int at = sorted.size();
		while (at > 0 && sorted[at - 1].begin > e.begin) {
			at--;
		}
		sorted.insert(at, e);
	}
	const LineIndex &lines = p_doc->get_lines();
	edit->begin_complex_operation();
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
	if (p_fix.caret >= 0) {
		const LineIndex now(edit->get_text());
		const LangPosition caret = now.position_at(p_fix.caret);
		edit->deselect();
		edit->set_caret_line(caret.line, true, true, 0, 0);
		edit->set_caret_column(caret.column, true, 0);
	}
	edit->end_complex_operation();
}

// ---- The list ----

void HtmlCodeProblems::_update_gutter() {
	if (!edit) {
		return;
	}
	if (gutter < 0) {
		if (entries.is_empty()) {
			return; // Nothing to mark, and no gutter made for it.
		}
		gutter = edit->get_gutter_count();
		edit->add_gutter();
		edit->set_gutter_name(gutter, "html_ui_problems");
		edit->set_gutter_type(gutter, TextEdit::GUTTER_TYPE_ICON);
		edit->set_gutter_clickable(gutter, false);
		edit->set_gutter_overwritable(gutter, false);
	}
	const char *icons[] = { "StatusError", "StatusWarning", "NodeInfo", "NodeInfo" };
	Vector<int> worst;
	worst.resize_initialized(edit->get_line_count());
	for (int i = 0; i < worst.size(); i++) {
		worst.write[i] = -1;
	}
	for (const Entry &e : entries) {
		const int line = _text_line_of(e);
		if (line >= 0 && line < worst.size() && (worst[line] < 0 || e.problem.severity < worst[line])) {
			worst.write[line] = e.problem.severity;
		}
	}
	Ref<Texture2D> textures[4];
	for (int i = 0; i < 4; i++) {
		textures[i] = edit->get_theme_icon(StringName(icons[i]), EditorStringName(EditorIcons));
	}
	// This runs after every check, so while someone types: only the lines that show something else than they did are touched.
	bool any = false;
	for (int l = 0; l < worst.size(); l++) {
		const Ref<Texture2D> icon = worst[l] >= 0 ? textures[worst[l]] : Ref<Texture2D>();
		any = any || worst[l] >= 0;
		if (edit->get_line_gutter_icon(l, gutter) != icon) {
			edit->set_line_gutter_icon(l, gutter, icon);
		}
		if (worst[l] >= 0) {
			const Color color = worst[l] == SEVERITY_ERROR || worst[l] == SEVERITY_WARNING ? Color(1, 1, 1) : Color(1, 1, 1, 0.6);
			if (edit->get_line_gutter_item_color(l, gutter) != color) {
				edit->set_line_gutter_item_color(l, gutter, color);
			}
		}
	}
	edit->set_gutter_draw(gutter, any);
	if (any) {
		edit->set_gutter_width(gutter, int(edit->get_line_height()));
	}
}

int HtmlCodeProblems::get_gutter_severity(int p_line) const {
	if (!edit || gutter < 0 || p_line < 0 || p_line >= edit->get_line_count() || edit->get_line_gutter_icon(p_line, gutter).is_null()) {
		return -1;
	}
	int worst = -1;
	for (const Entry &e : entries) {
		if (_text_line_of(e) == p_line && (worst < 0 || e.problem.severity < worst)) {
			worst = e.problem.severity;
		}
	}
	return worst;
}

CodeTextEditor *HtmlCodeProblems::get_status_bar() const {
	if (CodeTextEditor *known = Object::cast_to<CodeTextEditor>(ObjectDB::get_instance(status_bar_id))) {
		return known;
	}
	for (Node *n = edit ? edit->get_parent() : nullptr; n; n = n->get_parent()) {
		if (CodeTextEditor *bar = Object::cast_to<CodeTextEditor>(n)) {
			return bar;
		}
	}
	return nullptr;
}

CodeTextEditor *HtmlCodeProblems::_get_status_bar() {
	CodeTextEditor *bar = get_status_bar();
	if (bar && bar->get_instance_id() != status_bar_id) {
		status_bar_id = bar->get_instance_id();
		bar->connect(SNAME("show_errors_panel"), callable_mp(this, &HtmlCodeProblems::_status_panel_requested).bind(true));
		bar->connect(SNAME("show_warnings_panel"), callable_mp(this, &HtmlCodeProblems::_status_panel_requested).bind(false));
	}
	return bar;
}

// The script editor lists a script's errors and warnings in its status bar (a button each with a count, the first error beside them)
// and a panel under the text those buttons open. An .html or .css file in it gets the same: the counts and the first error are set
// here, and the buttons open this class's list, which holds every problem, notes and hints too.
void HtmlCodeProblems::_update_status_bar(int p_errors, int p_warnings) {
	CodeTextEditor *bar = _get_status_bar();
	if (!bar) {
		return;
	}
	bar->set_error_count(p_errors);
	bar->set_warning_count(p_warnings);
	if (p_errors == 0) {
		status_errors_open = false;
	}
	if (p_warnings == 0) {
		status_warnings_open = false;
	}
	int first = -1;
	for (int i = 0; i < entries.size() && first < 0; i++) {
		if (entries[i].problem.severity == SEVERITY_ERROR) {
			first = i;
		}
	}
	if (first >= 0) {
		const Point2i at = get_problem_position(first);
		bar->set_error(entries[first].problem.message.replace("[", "[lb]"));
		bar->set_error_pos(at.x >= 0 ? at.x : entries[first].line, at.y >= 0 ? at.y : entries[first].column);
		status_error_set = true;
	} else if (status_error_set) {
		bar->set_error("");
		status_error_set = false;
	}
}

void HtmlCodeProblems::_status_panel_requested(bool p_show, bool p_errors) {
	(p_errors ? status_errors_open : status_warnings_open) = p_show;
	set_list_visible(status_errors_open || status_warnings_open);
}

void HtmlCodeProblems::_update_badge() {
	int errors = 0;
	int warnings = 0;
	for (const Entry &e : entries) {
		errors += e.problem.severity == SEVERITY_ERROR ? 1 : 0;
		warnings += e.problem.severity == SEVERITY_WARNING ? 1 : 0;
	}
	_update_status_bar(errors, warnings);
	const bool in_status_bar = (errors > 0 || warnings > 0) && get_status_bar();
	if (entries.is_empty()) {
		if (badge) {
			badge->hide();
		}
		if (list_open) {
			set_list_visible(false);
		}
		return;
	}
	if (in_status_bar) {
		// The script editor's own buttons show the counts; the badge is only for a file with notes and hints and nothing else.
		if (badge) {
			badge->hide();
		}
		return;
	}
	if (!badge) {
		badge = memnew(Button);
		badge->set_name("ProblemsBadge");
		badge->set_flat(true);
		badge->set_focus_mode(Control::FOCUS_NONE);
		badge->set_anchors_and_offsets_preset(Control::PRESET_BOTTOM_RIGHT);
		badge->set_h_grow_direction(Control::GROW_DIRECTION_BEGIN);
		badge->set_v_grow_direction(Control::GROW_DIRECTION_BEGIN);
		badge->set_offset(SIDE_RIGHT, -20 * EDSCALE);
		badge->set_offset(SIDE_BOTTOM, -20 * EDSCALE);
		badge->set_tooltip_text(TTR("Show or hide the list of problems."));
		badge->connect(SceneStringName(pressed), callable_mp(this, &HtmlCodeProblems::_badge_pressed));
		edit->add_child(badge, false, Node::INTERNAL_MODE_BACK);
	}
	String text;
	const struct {
		LangSeverity severity;
		const char *one;
		const char *many;
	} names[] = { { SEVERITY_ERROR, "error", "errors" }, { SEVERITY_WARNING, "warning", "warnings" }, { SEVERITY_INFORMATION, "note", "notes" }, { SEVERITY_HINT, "hint", "hints" } };
	LangSeverity worst = SEVERITY_HINT;
	for (const auto &n : names) {
		const int c = get_problem_count_of(n.severity);
		if (c > 0) {
			text += (text.is_empty() ? "" : ", ") + itos(c) + " " + (c == 1 ? n.one : n.many);
			worst = MIN(worst, n.severity);
		}
	}
	badge->set_text(text);
	badge->add_theme_color_override(SceneStringName(font_color), _severity_color(worst));
	badge->add_theme_color_override(SNAME("font_hover_color"), _severity_color(worst));
	badge->show();
}

void HtmlCodeProblems::_badge_pressed() {
	set_list_visible(!list_open);
}

void HtmlCodeProblems::set_list_visible(bool p_visible) {
	list_open = p_visible && !entries.is_empty();
	if (!list_open) {
		if (list_panel) {
			list_panel->hide();
		}
		return;
	}
	if (!list_panel) {
		list_panel = memnew(PanelContainer);
		list_panel->set_name("ProblemsList");
		list_panel->set_anchors_and_offsets_preset(Control::PRESET_BOTTOM_WIDE);
		list_panel->set_v_grow_direction(Control::GROW_DIRECTION_BEGIN);
		list_panel->set_offset(SIDE_RIGHT, -16 * EDSCALE);
		list_panel->set_offset(SIDE_BOTTOM, -42 * EDSCALE);
		list_panel->set_custom_minimum_size(Size2(0, 150 * EDSCALE));
		// The panel is drawn over the text: it needs a background of its own.
		Ref<StyleBoxFlat> panel_style;
		panel_style.instantiate();
		Color background = edit->get_theme_color(SNAME("background_color"), SNAME("CodeEdit"));
		background.a = 1.0;
		panel_style->set_bg_color(background.lerp(Color(1, 1, 1), 0.05));
		panel_style->set_border_color(background.lerp(Color(1, 1, 1), 0.25));
		panel_style->set_border_width(SIDE_TOP, 1);
		panel_style->set_content_margin_all(4 * EDSCALE);
		list_panel->add_theme_style_override(SceneStringName(panel), panel_style);
		list = memnew(Tree);
		list->set_columns(3);
		list->set_hide_root(true);
		list->set_column_titles_visible(false);
		list->set_select_mode(Tree::SELECT_ROW);
		list->set_column_expand(0, false);
		list->set_column_custom_minimum_width(0, 90 * EDSCALE);
		list->set_column_expand(2, false);
		list->set_column_custom_minimum_width(2, 70 * EDSCALE);
		list->connect("item_activated", callable_mp(this, &HtmlCodeProblems::_list_activated));
		list_panel->add_child(list);
		edit->add_child(list_panel, false, Node::INTERNAL_MODE_BACK);
	}
	list_panel->show();
	_update_list();
}

void HtmlCodeProblems::_update_list() {
	if (!list) {
		return;
	}
	list->clear();
	TreeItem *root = list->create_item();
	for (int i = 0; i < entries.size(); i++) {
		const Entry &e = entries[i];
		TreeItem *item = list->create_item(root);
		item->set_text(0, e.problem.severity == SEVERITY_INFORMATION ? "note" : lang_severity_name(e.problem.severity));
		item->set_custom_color(0, _severity_color(e.problem.severity));
		item->set_text(1, e.problem.message);
		item->set_tooltip_text(1, e.problem.message);
		item->set_text(2, vformat("%d:%d", e.line + 1, e.column + 1));
		item->set_text_alignment(2, HORIZONTAL_ALIGNMENT_RIGHT);
		item->set_metadata(0, i);
	}
}

void HtmlCodeProblems::_list_activated() {
	TreeItem *item = list ? list->get_selected() : nullptr;
	if (!item) {
		return;
	}
	const int index = item->get_metadata(0);
	ERR_FAIL_INDEX(index, entries.size());
	const Point2i at = get_problem_position(index);
	if (at.x < 0) {
		return;
	}
	edit->deselect();
	edit->set_caret_line(at.x, true, true, 0, 0);
	edit->set_caret_column(at.y, true, 0);
	edit->grab_focus();
}
