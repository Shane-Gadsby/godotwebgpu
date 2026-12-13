/**************************************************************************/
/*  html_code_problems.h                                                  */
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

#include "../language/lang_problems.h"

#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "scene/main/node.h"

class Button;
class CodeEdit;
class CodeTextEditor;
class HtmlCodeEditor;
class PanelContainer;
class PopupMenu;
class Tree;

// Problems while you type (task 278; modules/html_ui/DESIGN.md, "Problems and quick fixes"): the .html and .css text's findings
// (language/lang_problems.h) as wavy underlines with tooltips, a list, and Alt+Enter quick fixes. A child of the HtmlCodeEditor of a
// CodeEdit; it reads the editor's document (never analyses it again), finds the problems on a worker thread after every change, so
// typing stays as fast as without it, and listens for `document_changed`. The colour contrast warnings of HtmlCodeColors (task 276)
// are shown with the rest.
//
// The underlines are drawn from a document that may be a change behind the text (the way the highlighter's colours are): they move
// with the lines, and the caret's own line, which is the one being typed in, shows none until the new result is there.
class HtmlCodeProblems : public Node {
	GDCLASS(HtmlCodeProblems, Node);

	struct Entry {
		HtmlUI::LangDiagnostic problem;
		int line = 0; // 0-based, in the document the problems were found for.
		int column = 0;
		int end_column = 0; // On the first line.
		Rect2 rect; // Where the underline was drawn last, in the CodeEdit's coordinates.
	};

	HtmlCodeEditor *owner = nullptr;
	CodeEdit *edit = nullptr;

	Ref<HtmlUI::ProjectIndex> project_index; // Set by a test or a tool: read instead of the editor's own.
	Ref<HtmlUI::LangDocument> problems_doc; // The document `entries` belong to.
	Vector<Entry> entries;
	int gutter = -1; // The text edit's gutter that marks the lines with a problem (task 316): the worst one's icon.
	Vector<HtmlUI::LangDiagnostic> found; // From lang_find_problems().
	Vector<HtmlUI::LangDiagnostic> extra; // From others (the contrast warnings).
	Vector<HtmlUI::LangDiagnostic> merged_extra; // The extra ones for problems_doc.
	ObjectID watched_sheet; // The .css file's resource in the cache (not held: a page that loads the file again must get a fresh one): a Theme sheet is read again when it changes, and its warnings change with it.

	// The work in flight.
	Mutex job_mutex;
	WorkerThreadPool::TaskID task_id = WorkerThreadPool::INVALID_TASK_ID;
	bool again = false;
	Ref<HtmlUI::LangDocument> job_doc;
	Ref<HtmlUI::ProjectIndexSnapshot> job_snapshot;
	HtmlUI::LangProblemOptions job_options;
	Vector<HtmlUI::LangDiagnostic> job_result;
	bool job_ready = false;

	String hover_tooltip;
	bool list_open = false;
	Button *badge = nullptr;
	PanelContainer *list_panel = nullptr;
	Tree *list = nullptr;
	PopupMenu *menu = nullptr;
	Vector<HtmlUI::LangQuickFix> menu_fixes;
	Vector<bool> menu_is_header; // Parallel to menu_fixes: the entry names a problem, the fixes below it are for it.
	uint64_t menu_version = 0;

	// The script editor's own status bar (task 222): the error and warning counts, the first error, and the buttons that open the list.
	ObjectID status_bar_id;
	bool status_errors_open = false;
	bool status_warnings_open = false;
	bool status_error_set = false; // this class put the status bar's error text

	static void _job_thunk(void *p_self);
	void _request();
	void _job_done();
	void _wait_for_job();
	void _adopt(const Ref<HtmlUI::LangDocument> &p_doc, const Vector<HtmlUI::LangDiagnostic> &p_found);
	void _rebuild_entries();
	Vector<HtmlUI::LangDiagnostic> _theme_sheet_problems(const Ref<HtmlUI::LangDocument> &p_doc) const;
	void _watch_sheet();
	void _sheet_changed();
	void _attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);
	void _document_changed();
	void _colors_changed();
	void _index_changed();
	void _gui_input(const Ref<InputEvent> &p_event);
	void _draw_overlay();
	void _update_badge();
	CodeTextEditor *_get_status_bar();
	void _update_status_bar(int p_errors, int p_warnings);
	void _status_panel_requested(bool p_show, bool p_errors);
	void _update_gutter();
	void _update_list();
	void _list_activated();
	void _badge_pressed();
	void _menu_id_pressed(int p_id);
	HtmlUI::LangProblemOptions _read_options() const;
	Ref<HtmlUI::ProjectIndexSnapshot> _get_snapshot() const;
	String _indent_unit() const;
	bool _is_quick_fix_key(const Ref<InputEventKey> &p_key) const;
	Rect2 _char_rect(int p_line, int p_column) const;
	bool _entries_usable() const;
	int _text_line_of(const Entry &p_entry) const;
	String _tooltip_text_for(const Vector<int> &p_entries) const;
	Vector<int> _entries_at(int p_text_line, int p_text_column, bool p_touching) const;
	Color _severity_color(HtmlUI::LangSeverity p_severity) const;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	static HtmlCodeProblems *attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);
	static HtmlCodeProblems *get_for(const CodeEdit *p_edit);

	// The problems of the last result (and the contrast ones), sorted by position, with the document they were found in.
	const Vector<HtmlUI::LangDiagnostic> &get_found() const { return found; }
	int get_problem_count() const { return entries.size(); }
	// The gutter mark of a line (0-based, in the text): the severity of its worst problem, -1 for none. For tests.
	int get_gutter_severity(int p_line) const;
	int get_problem_count_of(HtmlUI::LangSeverity p_severity) const;
	HtmlUI::LangDiagnostic get_problem(int p_index) const;
	// 0-based line and column in the text now, -1 when the problem has no place there at the moment.
	Point2i get_problem_position(int p_index) const;
	// Where the problem's underline was drawn at the last frame, in the CodeEdit's coordinates (empty before one was).
	Rect2 get_problem_rect(int p_index) const;
	// Whether the problem's underline is drawn now: it has a line in the text, and is not on the caret's line while the document is a
	// change behind (the line being typed in).
	bool is_problem_shown(int p_index) const;
	// The text the CodeEdit shows as the tooltip on a problem.
	String get_problem_tooltip(int p_index) const;
	bool is_ready() const { return task_id == WorkerThreadPool::INVALID_TASK_ID && !again && problems_doc.is_valid() && owner_is_current(); }
	bool owner_is_current() const;

	// A project index to check names against instead of the editor's (for tests and tools); null goes back to the editor's.
	void set_project_index(const Ref<HtmlUI::ProjectIndex> &p_index);

	// Extra findings other features make (task 276's contrast warnings), shown and listed with these.
	void set_extra_problems(const Vector<HtmlUI::LangDiagnostic> &p_problems);

	// Alt+Enter: the fixes for the problems at the caret, in a menu at the caret. The fixes are made from the text as it is now.
	Vector<HtmlUI::LangQuickFix> get_quick_fixes_at_caret();
	bool show_quick_fixes();
	PopupMenu *get_quick_fix_menu() const { return menu; }
	void apply_quick_fix(const HtmlUI::LangQuickFix &p_fix, const Ref<HtmlUI::LangDocument> &p_doc);

	// The list of problems (a panel over the bottom of the editor).
	void set_list_visible(bool p_visible);
	bool is_list_visible() const { return list_open; }
	Tree *get_list() const { return list; }
	Button *get_badge() const { return badge; }
	// The script editor's status bar this edit sits in (null for an edit in the HTML UI screen, which has none).
	CodeTextEditor *get_status_bar() const;

	HtmlCodeProblems();
	~HtmlCodeProblems();
};
