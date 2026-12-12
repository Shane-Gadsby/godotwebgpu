/**************************************************************************/
/*  lang_model.h                                                          */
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

#include "lang_document.h"
#include "project_index.h"

#include "core/templates/hash_map.h"

// The types of what a page's expressions read (task 314): what `item.` offers in `bind:text="item.|"`. An Expression has no types, the
// model is whatever the script holds, so the types come from the text of the project's scripts and from the engine:
//
//   - a script's `var items: Array[Item]`, `var pos := Vector2(1, 2)`, `var user = {"name": "x"}`, `func get_item() -> Item` (read by
//     language/lang_script.cpp, never run);
//   - the classes the project declares: `class_name Item` scripts and inner `class Item:` blocks, with their `extends` chain;
//   - the engine's built-in types (the members and methods of Variant types) and native classes (ClassDB);
//   - the row variables of an enclosing `bind:for="item in items"`: the element type of what it loops over.
//
// A path is followed through members (`a.b`), indexing (`a[0]`) and calls of a method that says its type (`a.get(1).x`). Where the text
// does not say, the type is unknown and nothing is offered; a wrong guess is worse than none. Pure: no editor, any thread.

namespace HtmlUI {

// What is known of one value's type.
struct LangModelType {
	String name; // "Item", "Vector2", "Node", "Array", "Dictionary", "int"; empty when unknown.
	String element; // The element of Array[T] (and the value of Dictionary[K, V]); empty when unknown.
	Vector<String> keys; // The keys of a dictionary literal.
	Vector<String> element_keys; // The keys of the dictionaries an array literal holds.

	bool is_known() const { return !name.is_empty(); }
};

struct LangModelMember {
	enum Kind : uint8_t {
		PROPERTY, // a var or a property
		CONSTANT,
		METHOD,
		KEY, // a key of a dictionary literal
	};
	Kind kind = PROPERTY;
	String name;
	String type; // "int", "Array[Item]"; empty when unknown.
	String detail; // A method's parameters.
	String source; // The class or file it is declared in.
};

struct LangModelContext {
	// The scripts that answer the page, in order (the first that has a name wins): the page's own, then the others.
	Vector<Ref<LangDocument>> scripts;
	// Every script of the project: where a class is looked up by its class_name or its path.
	Vector<Ref<LangDocument>> project_scripts;
	// The row variables in force at the place, by name; `$item` and `$index` are among them.
	HashMap<String, LangModelType> variables;

	// The scripts a page is given by the index (get_member_candidates: which that is narrows as the index learns more), and all of them.
	static LangModelContext from_snapshot(const Ref<ProjectIndexSnapshot> &p_snapshot, const String &p_html_path);
};

class LangModel {
public:
	// The type a declaration says (`Array[Item]`, `const:Color`) with the keys its literal has.
	static LangModelType type_from_text(const String &p_type, const Vector<String> &p_keys = Vector<String>(), const Vector<String> &p_element_keys = Vector<String>());
	// The type of a path like `a.b[0].c` or `a.get(1).x` (no spaces needed); unknown when any step is.
	static LangModelType resolve(const LangModelContext &p_context, const String &p_path);
	// What indexing, or a `for` loop over, a value gives.
	static LangModelType element_of(const LangModelContext &p_context, const LangModelType &p_type);
	// The members and methods a path of this type offers, the type's own first.
	static Vector<LangModelMember> members_of(const LangModelContext &p_context, const LangModelType &p_type);
	// Whether a type name is one of the engine's built-in types.
	static bool is_builtin_type(const String &p_name);
};

} // namespace HtmlUI
