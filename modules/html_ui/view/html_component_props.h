/**************************************************************************/
/*  html_component_props.h                                                */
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

#include "core/object/script_language.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/variant.h"

// A component's exported script variables as attributes (task 636): `@export var max_hp := 3` is set by `<ui-bar max-hp="5">`, in the
// variable's own type. This file is the one place that knows which variables a component script exports, how an attribute's text becomes a
// value of the variable's type (and back, for the designer's Inspector), and what a bad value says. The component registry
// (view/html_component.cpp) applies them; the editor's Inspector and the language server read the same list.

namespace HtmlUI {

struct ComponentExport {
	StringName name; // The script's variable as the script calls it ("max_hp", or "MaxHp" for a C# member).
	String attribute; // The attribute that sets it, in kebab-case ("max-hp").
	Variant::Type type = Variant::NIL; // NIL with is_variant: a variable with no declared type, which takes anything.
	bool is_variant = false;
	PropertyHint hint = PROPERTY_HINT_NONE;
	String hint_string;
	StringName class_name; // An Object variable's class.
	uint32_t usage = PROPERTY_USAGE_DEFAULT;
	Variant default_value; // What the script starts with, when the script can say (the editor's reading of it); NIL otherwise.
	bool has_default = false;
};

class ComponentProps {
public:
	// "max_hp" and "MaxHp" both give "max-hp": the attribute that sets the variable.
	static String attribute_for(const String &p_variable);
	// The attribute name as the page may spell it ("max_hp", "Max-Hp") in the form attribute_for() gives.
	static String normalise_attribute(const String &p_attribute);

	// The exported variables of a script (its own and its base scripts'), in declaration order. A variable is exported when the editor would
	// show it in the Inspector (`@export`, C# `[Export]`); a plain `var` is not, so a page cannot reach a script's private state.
	// p_with_defaults (the editor, which does not run the script) also asks the script for each variable's initial value.
	static void collect(const Ref<Script> &p_script, Vector<ComponentExport> &r_exports, bool p_with_defaults = false);
	// The export an attribute name sets (any spelling), or null.
	static const ComponentExport *find(const Vector<ComponentExport> &p_exports, const String &p_attribute);

	// Attribute text to a value of the variable's type: int, float, bool, String, Color (CSS colours), an enum by name or number, a vector
	// as "x y", an Array or Dictionary as JSON, a resource as its "res://" path. False with r_what (what is wrong) and r_fix (what to
	// write instead) when the text cannot be one. p_sandbox is a sandboxed page's attribute: a Resource is never loaded from text then (a
	// .tres can carry a script that runs on load, and the path would skip the view's allowed roots), so the game passes it with bind:attr.
	static bool from_text(const ComponentExport &p_export, const String &p_text, Variant &r_value, String &r_what, String &r_fix, bool p_sandbox = false);
	// A real value, from a `bind:` attribute, to what the variable takes: the same value when the type fits, a conversion Godot allows
	// (an int to a float), text parsed as an attribute's would be. False with r_what and r_fix when it cannot.
	static bool from_value(const ComponentExport &p_export, const Variant &p_value, Variant &r_value, String &r_what, String &r_fix, bool p_sandbox = false);
	// The attribute text of a value (the Inspector writes it back to the page). Empty for what text cannot carry (see is_text_type()).
	static String to_text(const ComponentExport &p_export, const Variant &p_value);
	// Whether the attribute's text can carry the variable's type (an Object or a Callable cannot, but `bind:` can pass them).
	static bool is_text_type(const ComponentExport &p_export);
	// An int or String variable with an enum hint: its names and, for an int, the values.
	static bool get_enum(const ComponentExport &p_export, Vector<String> &r_names, Vector<int64_t> &r_values);
	// "an int", "a Color", "an Array of int": the type in words, for messages and the language server's hover.
	static String describe_type(const ComponentExport &p_export);
};

} // namespace HtmlUI
