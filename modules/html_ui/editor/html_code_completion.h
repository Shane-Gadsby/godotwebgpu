/**************************************************************************/
/*  html_code_completion.h                                                */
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

#include "../language/lang_completion.h"

#include "core/templates/hash_map.h"
#include "scene/main/node.h"
#include "scene/resources/texture.h"

class CodeEdit;
class HtmlCodeEditor;

// The completion popup of .html and .css text (task 275): a child of the HtmlCodeEditor, it asks lang_complete() what the caret may
// be completed with, hands the answer to the CodeEdit's own popup (the one GDScript uses: icons, swatches, fuzzy matching) and applies
// the chosen item itself, so a property gets its colon, an attribute its quotes and a function its parenthesis. A card with the
// selected item's words is drawn beside the popup (draw_card(), called from the editor's overlay). Nothing here analyses the text: the
// document comes from the editor (get_current_document(), analysed once per change) and the project from EditorHtmlLanguage.
class HtmlCodeCompletion : public Node {
	GDCLASS(HtmlCodeCompletion, Node);

	HtmlCodeEditor *owner = nullptr;
	CodeEdit *edit = nullptr;

	// The list on screen, and where it was asked for.
	HtmlUI::LangCompletionResult result;
	HashMap<String, int> by_label;
	HashMap<String, int> by_key; // Snippet items (Emmet, live templates) by their unique insert text: labels may repeat.
	int request_line = -1;
	int start_column = 0; // Where the typed word begins on request_line.
	int after_caret = 0; // Characters of the word that follow the caret (a Tab replaces them too).
	uint64_t suppress_version = 0; // The text version a confirmed item made: no list opens for it.
	bool forced_next = false; // Ctrl+Space was pressed: the next request is a forced one.
	bool has_abbreviation = false; // The list on screen has an Emmet abbreviation.
	bool templates_next = false; // Ctrl+J was pressed: the next list is the live templates only.
	bool request_queued = false;
	int previous_line = -1; // The caret line and its length at the last change: a longer line means something was typed.
	int previous_length = 0;
	bool follow_up = false;
	bool waiting_for_document = false; // A request is held until the threaded analysis of the text is back.
	bool waiting_forced = false;
	int waiting_line = -1;
	Rect2 card_rect; // Where the card was drawn last (empty when it is not).
	bool files_valid = false;
	Vector<String> files_cache;

	void _on_text_changed();
	void _queue_request(bool p_follow_up);
	void _run_queued_request();
	void _on_requested();
	void _on_document_changed();
	void _on_files_changed();
	Variant _word_hook(int p_line, int p_column) const;
	bool _confirm_hook(bool p_replace, int p_index);
	bool _can_skip_request() const;
	void _publish(const HtmlUI::LangCompletionResult &p_result, const Ref<HtmlUI::LangDocument> &p_doc);
	Ref<Texture2D> _icon_for(HtmlUI::LangCompletionKind p_kind) const;
	Color _color_for(HtmlUI::LangCompletionKind p_kind) const;
	HtmlUI::LangCompletionEnvironment _make_environment();
	const HtmlUI::LangCompletionItem *_item_for(const Dictionary &p_option) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	static HtmlCodeCompletion *attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);

	// Ctrl+Space: the next list is made even where nothing was typed.
	void note_forced_request() { forced_next = true; }
	// Ctrl+J: the live templates of the caret's place, whatever has been typed.
	void request_templates();
	// Opens the list now (the editor's own typing rules call this after they changed the text).
	void request(bool p_forced = false);
	bool is_open() const;
	// The labels on the popup, in order: for tests and tools.
	Vector<String> get_open_labels() const;
	const HtmlUI::LangCompletionResult &get_result() const { return result; }
	// Draws the selected item's card beside the popup. Called while the CodeEdit draws.
	void draw_card();
	// Whether the popup or its card is over a rectangle of the editor: what draws over the text afterwards (colour swatches) keeps off it.
	bool covers(const Rect2 &p_rect) const;
	// A key that changes what the popup does. Returns true when it was used.
	bool handle_key(const Ref<InputEventKey> &p_key);

	HtmlCodeCompletion();
};
