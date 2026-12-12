/**************************************************************************/
/*  html_ui_changes_pane.h                                                */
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

#include "style_tools.h"

#include "core/variant/array.h"
#include "scene/gui/box_container.h"

class Button;
class Label;
class RichTextLabel;

// The Changes tab of the UI main screen, as the dev tools' Changes drawer: what the edits of this session did to each file, as a line
// diff against the text the file had when it was first opened or edited, and a button that puts every file back.
//
//   revert_requested()    the user pressed "Revert all"
class HtmlUIChangesPane : public VBoxContainer {
	GDCLASS(HtmlUIChangesPane, VBoxContainer);

public:
	struct FileChange {
		String file;
		Vector<HtmlUI::StyleDiffLine> lines;
	};

private:
	Label *summary = nullptr;
	Button *revert_button = nullptr;
	RichTextLabel *view = nullptr;
	Vector<FileChange> changes;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	// The files that differ, each with its diff lines. An empty list shows that nothing changed.
	void set_changes(const Vector<FileChange> &p_changes);
	int get_change_count() const { return changes.size(); }
	// One line per file and diff line, for the tests: `file res://a.html`, `@@ 4`, `-old`, `+new`, ` same`.
	Vector<String> describe() const;
	void test_revert() { emit_signal("revert_requested"); }

	HtmlUIChangesPane();
};
