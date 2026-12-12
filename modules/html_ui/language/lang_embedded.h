/**************************************************************************/
/*  lang_embedded.h                                                       */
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

#include "lang_types.h"

namespace HtmlUI {

// HTML and CSS that sit inside the string literals of a script or a scene (task 281): the strings a script hands to HtmlView and
// HtmlElement (`query_selector(".card")`, `add_class("on")`, `get_element_by_id("hero")`), and what a .tscn or .tres holds (the paths
// of its style sheets and pages, an inline `source`, the custom properties a theme override follows). Nothing here reads a file: the
// scanners take text and return where the strings are, the symbols come from lang_embedded_symbols().

// One string literal, decoded. A literal's escapes (`\n`, `\"`, `\\`, `\uXXXX`) make the decoded text differ from the file's, so
// every decoded character remembers its file offset and whether it is the file's own character; a range of the decoded text can
// be edited in place only when it is plain and contiguous (map_range).
struct LangDecodedString {
	int begin = 0; // The opening quote (or the prefix's first character is not included: the quote itself).
	int end = 0; // One past the closing quote; the end of the scan when the literal never closes.
	bool closed = false;
	String text;
	Vector<int> offsets; // The file offset of each decoded character.
	Vector<uint8_t> plain; // 1: the decoded character is the character written at that offset.

	// The file range of a range of the decoded text, false when it is empty or crosses an escape.
	bool map_range(const LangRange &p_decoded, LangRange &r_file) const;
};

// Reads the literal whose opening quote is at p_quote_at (`"`, `'`, or the triple of either). p_multiline: a raw newline does not end
// it (scene files; GDScript's triple quoted strings are always multiline). p_raw: no escapes (GDScript's r"...").
bool lang_read_string_literal(const String &p_text, int p_quote_at, bool p_multiline, bool p_raw, LangDecodedString &r_out);

// What the text of a string is, which decides how it is read.
enum LangEmbeddedKind : uint8_t {
	EMBED_SELECTOR, // a CSS selector list: classes, ids and component tags in it are uses
	EMBED_ID, // an element id
	EMBED_CLASS, // one class name
	EMBED_CLASS_LIST, // class names separated by white space (the value of a class attribute)
	EMBED_CUSTOM_PROPERTY, // a custom property name, `--brand`; any other text is not one
	EMBED_VARIABLE_EXPRESSION, // text that holds custom property names: `var(--brand)`, `--brand`
	EMBED_COMPONENT_TAG, // a tag name that may be a component's
	EMBED_HTML, // a page: read as an .html file
	EMBED_CSS, // a style sheet: read as a .css file
	EMBED_PATH, // the path of a page or a style sheet
};

struct LangStringUse {
	LangEmbeddedKind kind = EMBED_SELECTOR;
	LangDecodedString str;
	String call; // The function that takes it ("query_selector"), or what holds it in a scene ("source", "ext_resource").
};

// The strings a script passes to the HtmlView, HtmlElement and Theme functions that name HTML and CSS things (only the argument
// that does: not every string in the file). Comments are skipped.
void lang_scan_script_strings(const String &p_text, Vector<LangStringUse> &r_uses);

// The same for a .tscn or .tres: ext_resource paths of .html and .css files, the inline `source` of an HtmlDocument or CssStyleSheet,
// and the values of `theme_override_links`.
void lang_scan_scene_strings(const String &p_text, Vector<LangStringUse> &r_uses);

// A page of a scene and the scripts that answer its on:* handlers and bind: paths: the HtmlView's own script, then the scene's root
// node's (HtmlView looks in its component, its own script, its scene owner, then its models). A node that gives a `document` and
// neither has no script of its own to name: the field is empty.
struct LangSceneScreen {
	String html_path;
	String view_script;
	String owner_script;
};

// The pages a .tscn gives to nodes (`document = ExtResource("..")` of a .html or .htm) with the scripts around them.
void lang_scan_scene_screens(const String &p_text, Vector<LangSceneScreen> &r_screens);

// Whether a scene's text has anything the scanner reads (a cheap test, so a project's many scenes cost a substring search each).
bool lang_scene_has_html_content(const String &p_text);

// The symbols of one string at the file's offsets: classes, ids, custom properties, keyframes, font families, component tags and
// paths, every one with site SITE_STRING and the call in `detail`. A symbol inside an escape is left out.
void lang_embedded_symbols(const LangStringUse &p_use, Vector<LangSymbol> &r_symbols);

} // namespace HtmlUI
