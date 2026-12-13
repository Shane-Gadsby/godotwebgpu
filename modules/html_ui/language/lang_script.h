/**************************************************************************/
/*  lang_script.h                                                         */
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

// What the index reads from a .gd or .gdb script, by a line scan (not a GDScript parse): the top level declarations a page can name
// (`on:click="_on_pick"` calls a func, `bind:text="score"` reads a variable) and the attributes a component script reads. A
// declaration indented under another is not top level and is left out; `@export var` and the other annotations in front of
// a declaration are skipped. Braced scripts (.gdb) read the same, their `{` is after the signature.
struct LangScriptItem {
	enum Kind : uint8_t {
		FUNC,
		VAR,
		CONSTANT, // Not CONST: a macro in the Windows headers.
		SIGNAL,
		ENUM,
	};
	Kind kind = FUNC;
	String name;
	LangRange name_range;
	LangRange range; // The declaration's line (through its terminator).
	String detail; // A func's parameters as written ("event: HtmlEvent"), a var's type or value text, "" otherwise.
	bool is_static = false;
	bool is_exported = false;
	// What the declaration says of the type (task 314), by reading its text and never running it: a var's declared type
	// (`: Array[Item]`) or the type its initialiser shows (`Vector2(1, 2)`, `[]`, `{...}`), a func's `-> Item`. "const:Color" is a
	// constant of a type (`Color.RED`). Empty when the text does not say.
	String type;
	// The keys of a dictionary literal initialiser, and of the first dictionary of an array literal's elements.
	Vector<String> keys;
	Vector<String> element_keys;
};

// An inner class (`class Item:`) with the declarations at the first indentation of its body.
struct LangScriptClass {
	String name;
	String extends_name;
	Vector<LangScriptItem> items;
};

struct LangScriptInfo {
	Vector<LangScriptItem> items;
	String class_name; // `class_name Item`, empty when the script has none.
	String extends_name; // `extends Node`, `extends "res://a.gd"`, `extends Item`.
	Vector<LangScriptClass> classes; // The inner classes.
	// Attribute names the script reads from its host: get_attribute("x"), has_attribute("x"), and `name == "x"` (the parameter of
	// _attribute_changed). Sorted, without duplicates.
	Vector<String> attribute_reads;
	// The words inside the script's string literals ("btn primary" gives btn and primary, ".card > .title" gives card and title, "--accent"
	// stays whole): a class, id or custom property named there may be set at run time, so the problems feature does not call
	// it unused or unknown. Sorted, without duplicates.
	Vector<String> string_words;
};

void lang_scan_script(const String &p_text, LangScriptInfo &r_info);

// The words of the one-line string literals of any text (a scene's values, a <script> element's code), as LangScriptInfo::string_words
// holds them for a script. Sorted, without duplicates.
void lang_scan_string_words(const String &p_text, Vector<String> &r_words);

} // namespace HtmlUI
