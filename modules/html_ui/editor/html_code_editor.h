/**************************************************************************/
/*  html_code_editor.h                                                    */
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

#include "../language/lang_document.h"
#include "../language/lang_editing.h"
#include "../language/lang_format.h"

#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "editor/script/syntax_highlighters.h"
#include "scene/main/node.h"

class CodeEdit;
class HtmlCodeCompletion;
class HtmlCodeEditor;
class HtmlCodeSnippets;

// The syntax colours of .html and .css, from the language service's tokens (modules/html_ui/DESIGN.md, "The code editor"). One is
// made per text editor; it is the script editor's highlighter for .html, .htm and .css files, and the HTML UI screen's Source view
// uses the same class. It owns nothing but the colours: the document it paints from belongs to the HtmlCodeEditor of the same
// CodeEdit, which it creates on the first update_cache() when the script editor did not.
class HtmlCodeHighlighter : public EditorSyntaxHighlighter {
	GDCLASS(HtmlCodeHighlighter, EditorSyntaxHighlighter);

	Color text_color;
	Color colors[HtmlUI::TOKEN_KIND_COUNT];

	HtmlCodeEditor *_get_code_editor() const;

public:
	virtual String _get_name() const override { return TTR("HTML and CSS"); }
	virtual PackedStringArray _get_supported_languages() const override;
	virtual Ref<EditorSyntaxHighlighter> _create() const override;
	virtual void _update_cache() override;
	virtual Dictionary _get_line_syntax_highlighting_impl(int p_line) override;

	void load_colors();
	Color get_token_color(HtmlUI::LangTokenKind p_kind) const { return colors[p_kind]; }
};

// The one editor behaviour of .html and .css text, shared by the script editor's text tab and the HTML UI screen's Source view: it
// is a child of the CodeEdit, keeps a LangDocument of the text (analysed on a worker thread after every change, so typing stays
// fast; a stale document is shifted line by line until the new one arrives), and gives the CodeEdit what the language service
// knows: colours (through HtmlCodeHighlighter), fold regions, bracket and tag matching with a jump, comment toggling and the smart
// typing rules of language/lang_editing.h. Later features (completion, hover, problems) read get_document() and listen for
// `document_changed` instead of analysing the text again.
class HtmlCodeEditor : public Node {
	GDCLASS(HtmlCodeEditor, Node);

	CodeEdit *edit = nullptr;
	ObjectID highlighter_id;
	String explicit_path;
	String pushed_path; // The file whose unsaved text this editor put into the project index (editor_html_language.h).

	// The document being painted, and which of its lines the text's lines are (empty: the same). generation counts the text's
	// changes; a document is current when it was made at the generation the text has.
	Ref<HtmlUI::LangDocument> document;
	uint64_t document_generation = 0;
	Vector<int> line_map;
	uint64_t generation = 1;

	// The analysis in flight.
	Mutex job_mutex;
	WorkerThreadPool::TaskID task_id = WorkerThreadPool::INVALID_TASK_ID;
	String job_text;
	String job_path;
	uint64_t job_version = 0;
	uint64_t job_generation = 0;
	Vector<int> job_map;
	Ref<HtmlUI::LangDocument> job_result;
	uint64_t job_usec = 0; // How long the job took (under job_mutex).
	uint64_t analysis_usec[8] = {}; // The last analyses, on the spot or on the thread (0: none yet).
	int analysis_next = 0;
	void _note_analysis(uint64_t p_usec);
	bool analysis_deferred = false;
	void _defer_analysis();
	void _run_deferred_analysis();

	HtmlUI::LangMatch match;
	// The document's fold ranges in its own lines, shifted by line_map into the text's while the document is behind.
	Vector<HtmlUI::LangFoldRange> document_folds;
	HtmlCodeCompletion *completion = nullptr;
	HtmlCodeSnippets *snippets = nullptr;

	static void _job_thunk(void *p_self);
	void _start_job();
	void _job_done();
	void _adopt(const Ref<HtmlUI::LangDocument> &p_document, uint64_t p_generation, const Vector<int> &p_map);
	void _share_unsaved_text();
	void _wait_for_job();

	void _attach(CodeEdit *p_edit);
	void _text_changed();
	void _text_set();
	void _lines_edited(int p_from, int p_to);
	void _caret_changed();
	void _gui_input(const Ref<InputEvent> &p_event);
	void _draw_overlay();

	static void _edit_line_map(Vector<int> &r_map, int p_from, int p_to, int p_line_count);

	void _update_folds();
	void _update_match();
	bool _handle_key(const Ref<InputEventKey> &p_key);
	bool _rename_tag_pair(const String &p_replacement, int p_delete_direction);
	bool _caret_may_be_in_tag_name() const;
	void _menu_id_pressed(int p_id);
	void _update_menu();
	void _apply_edits(const Ref<HtmlUI::LangDocument> &p_document, const Vector<HtmlUI::SourceEdit> &p_edits);
	void _apply_typed(const Ref<HtmlUI::LangDocument> &p_document, const HtmlUI::LangTyped &p_typed);
	void _set_caret_offsets(int p_selection_origin, int p_caret);
	String _indent_unit() const;
	bool _get_selection_offsets(const Ref<HtmlUI::LangDocument> &p_document, int &r_begin, int &r_end) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Makes the behaviour for a CodeEdit (a no-op when it already has one) and, unless p_with_highlighter is false, gives it the
	// colours too. p_path names the language (".html", ".css"); empty takes it from the edited resource of the highlighter.
	static HtmlCodeEditor *attach(CodeEdit *p_edit, const String &p_path = String(), bool p_with_highlighter = true);
	// The behaviour of a CodeEdit the highlighter is on, made when missing; null when the edit does not use our highlighter.
	static HtmlCodeEditor *ensure_for_highlighter(CodeEdit *p_edit, HtmlCodeHighlighter *p_highlighter);
	static HtmlCodeEditor *get_for(const CodeEdit *p_edit);
	// Highlighter, shortcuts: called once when the editor starts.
	static void register_with_editor();

	void set_path(const String &p_path);
	String get_path() const;
	bool is_active() const;

	// The document the text is painted from: the last analysis, one change behind while typing. get_current_document() is exactly
	// the text (analysed on the spot when the last analysis is older).
	Ref<HtmlUI::LangDocument> get_document() const { return document; }
	Ref<HtmlUI::LangDocument> get_current_document();
	bool is_document_current() const;
	// True when analysing the text again costs so little (under 10 ms) that a key press may do it on the main thread (a small file). A large one
	// is left to the thread, and what asks for it waits for document_changed.
	bool is_analysis_cheap() const;
	// Which line of get_document() a line of the text shows, -1 for none (a line typed since).
	int get_document_line(int p_line) const;
	void request_analysis();
	// Takes back the unsaved text this editor handed the project index, for an editor that goes out of view (its file is saved first).
	void release_buffer();

	// The commands the keys run (also for menus): toggle comment, jump to the matching bracket, quote or tag, and the folding of
	// lines. The CodeEdit carries the first two as the metas "toggle_comment" and "jump_to_match" (Callables, no arguments), which is
	// how the script editor's text tab puts them in its Edit menu and its context menu.
	void toggle_comment();
	void jump_to_match();
	void toggle_fold_line();
	void fold_all_lines();
	void unfold_all_lines();

	// Adds Toggle Comment, Jump to Matching, the folding commands and Reformat Code to the CodeEdit's own context menu (the HTML UI
	// screen's Source view; the script editor's text tab has its own menus). A no-op when they are there.
	void add_context_menu_entries();

	// Reformat Code (Ctrl+Alt+L, task 283): the selected lines, or the whole file, laid out as JetBrains Rider's Reformat Code does
	// (language/lang_format.h), as one undo step with the caret kept on the same token. Unless p_report_errors is off (formatting on
	// save, which stays silent) it says why it could not. The CodeEdit carries this as the meta "reformat_code", which is how the
	// script editor's text tab runs it for a file it holds as plain text.
	void reformat_code(bool p_report_errors = true);
	// The style: the editor's indentation and the Behavior > Formatting settings, then the project's .editorconfig over them.
	HtmlUI::LangFormatOptions get_format_options() const;
	const HtmlUI::LangMatch &get_match() const { return match; }
	// What the caret is next to, for scripts and tests: kind ("none", "bracket", "quote" or "tag"), from and to as Vector2i (begin and
	// end offset in the text; (-1, -1) when it has no partner) and matched.
	Dictionary get_match_info() const;
	// The completion popup of this editor (task 275), made with it.
	HtmlCodeCompletion *get_completion() const { return completion; }
	// Emmet, live templates and Wrap with Abbreviation (task 284).
	HtmlCodeSnippets *get_snippets() const { return snippets; }
	// One level of indentation as the editor writes it.
	String get_indent_unit() const { return _indent_unit(); }

	HtmlCodeEditor();
	~HtmlCodeEditor();
};
