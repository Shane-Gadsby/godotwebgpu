/**************************************************************************/
/*  html_code_snippets.h                                                  */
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

#include "../language/lang_emmet.h"
#include "../language/lang_snippet.h"

#include "scene/main/node.h"

class CodeEdit;
class HtmlCodeEditor;
class Label;
class LineEdit;
class PopupPanel;

// Emmet abbreviations, live templates and Wrap with Abbreviation in the code editor (task 284). A child of the HtmlCodeEditor. It puts
// an expansion in the text and then steps through its fields with Tab (Shift+Tab back, Enter ends in the exit place, Escape stops),
// keeping every field's range through the edits made in it, mirroring a field that appears more than once. Nothing here decides what an
// abbreviation expands to: language/lang_emmet.* and language/lang_snippet.* do, the completion popup offers the items
// (editor/html_code_completion.*) and calls insert() to apply one.
class HtmlCodeSnippets : public Node {
	GDCLASS(HtmlCodeSnippets, Node);

	struct Field {
		Vector<HtmlUI::LangRange> ranges; // Absolute offsets in the text; ranges[0] is the one typed into.
	};

	HtmlCodeEditor *owner = nullptr;
	CodeEdit *edit = nullptr;

	// The session: the fields of the last insertion, which one is active, where the caret ends, and the text and version the offsets
	// are true for.
	Vector<Field> fields;
	int exit_offset = 0;
	int active = -1;
	bool in_session = false;
	bool applying = false;
	// A key typed into a field that is written in other places: the key and the mirrored text are one undo step. The step is opened
	// before the editor takes the key and closed once the mirrors are written (or, if the key changed nothing, a frame later).
	bool keystroke_open = false;
	void _open_keystroke();
	void _close_keystroke();
	void _close_keystroke_later();
	String session_text;
	uint64_t session_version = 0;

	// Wrap with Abbreviation: the prompt.
	PopupPanel *wrap_popup = nullptr;
	LineEdit *wrap_edit = nullptr;
	Label *wrap_preview = nullptr;

	struct WrapTarget {
		int begin_line = 0;
		int begin_column = 0;
		int end_line = 0;
		int end_column = 0;
		String content;
		String indent;
	};

	void _on_text_changed();
	void _on_caret_changed();
	void _sync();
	void _end_session();
	void _activate(int p_field);
	void _select_offsets(int p_begin, int p_end);
	void _shift_ranges(int p_old_end, int p_delta, int p_skip_field, int p_skip_range);
	bool _replace_range(int p_field, int p_range, const String &p_text);
	bool _expand_at_caret();
	void _insert_range(const HtmlUI::LangSnippet &p_snippet, int p_begin_line, int p_begin_column, int p_end_line, int p_end_column);
	void _finish();
	WrapTarget _get_wrap_target() const;
	HtmlUI::LangEmmetResult _expand_wrap(const String &p_abbreviation, const WrapTarget &p_target);
	void _open_prompt();
	void _wrap_prompt_changed(const String &p_text);
	void _wrap_prompt_submitted(const String &p_text);
	// The prompt is shared by Wrap with Abbreviation and Surround with Live Template: which of them it answers.
	bool surround_mode = false;
	HtmlUI::LangSnippet _surround_snippet(const String &p_abbreviation, const WrapTarget &p_target, bool *r_found = nullptr) const;

protected:
	static void _bind_methods();

public:
	static HtmlCodeSnippets *attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);

	// Puts p_snippet over [p_begin_column, p_end_column) of a line, indented as the line is, and starts stepping through its fields.
	// One undo step. The line's own text left of p_begin_column stays.
	void insert(const HtmlUI::LangSnippet &p_snippet, int p_line, int p_begin_column, int p_end_column);
	// Replaces [begin, end) (offsets) with the snippet, indented for the line the range starts on.
	bool is_active() const { return in_session; }
	int get_active_field() const { return active; }
	int get_field_count() const { return fields.size(); }
	// The text of the field being edited (the one the caret is in); for tests and tools.
	String get_active_text() const;
	void cancel() { _end_session(); }

	// Tab, Shift+Tab, Enter and Escape in a session; Tab after an abbreviation or a template; the shortcuts of the commands below.
	// Returns true when the key was used.
	bool handle_key(const Ref<InputEventKey> &p_key);

	// Wrap with Abbreviation: the selection (or, with none, the caret's line) goes where the abbreviation puts it. Returns false when
	// the abbreviation is not valid.
	bool wrap_with_abbreviation(const String &p_abbreviation);
	// The small prompt that asks for the abbreviation and shows what it makes.
	void open_wrap_prompt();
	// The prompt for Surround with Live Template: the abbreviation of a template that holds $SELECTION$.
	void open_surround_prompt();
	// The selection (or the caret's line) goes where the template's $SELECTION$ is, and the template's fields are stepped through.
	// False when no template of that abbreviation holds $SELECTION$ where the selection is.
	bool surround_with_template(const String &p_abbreviation);
	LineEdit *get_wrap_edit() const { return wrap_edit; }
	Label *get_wrap_preview() const { return wrap_preview; }

	// Tab on what is before the caret: a live template whose abbreviation it is, else an Emmet abbreviation. False when it is neither.
	bool expand_at_caret() { return _expand_at_caret(); }

	// The paint of the fields over the text (called while the CodeEdit draws).
	void draw_fields();

	// The live templates in force: the built-in ones and the file the project setting html_ui/editor/live_templates/path names (a
	// file that does not parse is reported once and ignored). Read again when the file's modification time changes.
	// Under it, the editor-wide file (html_ui_templates.json in the editor's config folder): templates every project gets, which a
	// project's file replaces by abbreviation. A file of either kind that does not parse is left out and named in the error.
	static Vector<HtmlUI::LangTemplate> get_templates();
	static String get_templates_path();
	static String get_editor_templates_path();
	// Writes the file with the built-in templates when it is missing, and returns its path.
	static String ensure_templates_file();
	static String ensure_editor_templates_file();
	// What is wrong with the files, or empty.
	static String get_templates_error();
	// The Project > Tools items that open the files in the script editor (made from the built-in templates when missing).
	static void register_with_editor();
	// Whether Tab expands an Emmet abbreviation (editor setting text_editor/behavior/html/emmet_expand_with_tab). A test with no editor
	// settings forces the answer with p_override 0 or 1; -1 goes back to the setting.
	static bool is_emmet_tab_enabled();
	static void set_emmet_tab_override(int p_override);
	static void edit_templates_file();
	static void edit_editor_templates_file();

	HtmlCodeSnippets();
};
