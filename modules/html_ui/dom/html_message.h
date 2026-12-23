/**************************************************************************/
/*  html_message.h                                                        */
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

#include "core/string/ustring.h"

// One shape for what an author is told about their page (task 646):
//
//   HtmlView: res://ui/shop.html:12:5: <link href="theme.css">: the style sheet 'res://ui/theme.css' does not exist. Check the href: it is relative to this page.
//             ^ the page   ^line ^col   ^ what it is about (optional)  ^ what is wrong                                   ^ what to do (optional)
//
// The page is always named, the line and the column when the source says (0 when it does not: an element a script made, a template's
// own text), and the last sentence says what to do about it. Messages that already had this shape (the data bindings') keep it.
namespace HtmlUI {

// "res://ui/shop.html:12:5", "res://ui/shop.html:12", "res://ui/shop.html", or "<string>" for a page that has no file.
inline String html_message_place(const String &p_file, int p_line = 0, int p_column = 0) {
	String place = p_file.is_empty() ? String("<string>") : p_file;
	if (p_line > 0) {
		place += ":" + itos(p_line);
		if (p_column > 0) {
			place += ":" + itos(p_column);
		}
	}
	return place;
}

// The whole message. p_subject (`on:click="buy"`, `<link href="a.css">`) and p_fix may be empty.
inline String html_author_message(const String &p_file, int p_line, int p_column, const String &p_subject, const String &p_what, const String &p_fix) {
	String text = "HtmlView: " + html_message_place(p_file, p_line, p_column) + ": ";
	if (!p_subject.is_empty()) {
		text += p_subject + ": ";
	}
	text += p_what.strip_edges();
	if (!p_fix.is_empty()) {
		text += " " + p_fix.strip_edges();
	}
	return text;
}

} // namespace HtmlUI

// The message of a HtmlView method that was given an HtmlElement it cannot use: null, removed from the page, or from another view.
#define HTML_ELEMENT_NOT_VALID(m_method) "HtmlView." m_method "(): the element is null, was removed from the page, or belongs to another view. Get it again with get_element_by_id() or query_selector() after the page last changed."
