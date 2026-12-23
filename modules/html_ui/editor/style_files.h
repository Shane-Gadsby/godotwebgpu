/**************************************************************************/
/*  style_files.h                                                         */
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

#include "style_patch.h"

#include "core/templates/hash_map.h"

// Where the Styles panes read and write the files they patch, with the editor around them: a file that is open in the script editor
// with changes not yet saved is patched as its buffer says (the buffer is updated, the file is left alone), any other file is written
// at once and the editor is told, so nothing the user typed is lost and nothing stale is shown.

class HtmlUIStyleFiles {
public:
	// Reads a file: an unsaved editor buffer, else the disk.
	class TextSource : public HtmlUI::StyleTextSource {
		String own_path; // A file the caller holds the text of (its own document), "" for none.
		String own_text;

	public:
		void set_own(const String &p_path, const String &p_text) {
			own_path = p_path;
			own_text = p_text;
		}
		virtual String get_text(const String &p_file) const override;
	};

	// The text of an open, unsaved editor buffer of the file; false when the file is not open or has no unsaved changes.
	static bool get_unsaved_buffer(const String &p_path, String &r_text);
	// Saves the text. With an unsaved buffer the buffer takes the text instead and r_buffer_only says so. False with r_error when the
	// file cannot be written.
	static bool write_text(const String &p_path, const String &p_text, bool &r_buffer_only, String &r_error);

	// For the tests, which have no script editor: files listed here count as open in it with unsaved changes, their text the buffer's.
	static HashMap<String, String> &test_unsaved_buffers();
};
