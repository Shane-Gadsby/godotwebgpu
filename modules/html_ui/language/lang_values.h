/**************************************************************************/
/*  lang_values.h                                                         */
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

#include "core/math/color.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

namespace HtmlUI {

// What the engine accepts as the value of one CSS property, learnt by asking the engine (task 275). There is no per-property grammar in
// properties.json, and a second hand-written one would drift from the parser, so the answer comes from the same function the cascade
// and css_lint use (css_declaration_is_valid): every candidate keyword, unit and function is tried as the property's value, and what
// the parser takes is what a completion offers. The candidates are the engine's own keyword tables (css_get_keyword_vocabulary()) and a
// list of standard CSS words; a word the engine does not take is never offered, whatever the list says. The answers are computed on the
// first use of a property and kept (about a millisecond for a property).

enum LangValueFlag : uint32_t {
	VALUE_NUMBER = 1 << 0, // A plain number: opacity: 0.5
	VALUE_INTEGER = 1 << 1, // ... and fractions are refused: z-index: 3
	VALUE_LENGTH = 1 << 2, // 10px, 1em (and a bare 0)
	VALUE_PERCENTAGE = 1 << 3,
	VALUE_ANGLE = 1 << 4,
	VALUE_TIME = 1 << 5,
	VALUE_FLEX = 1 << 6, // 1fr
	VALUE_RESOLUTION = 1 << 7,
	VALUE_COLOR = 1 << 8,
	VALUE_URL = 1 << 9, // url(...)
	VALUE_STRING = 1 << 10,
	VALUE_ANY_IDENT = 1 << 11, // Any identifier is taken (font-family, animation-name, counter-reset): there is no keyword list.
	VALUE_IMAGE = 1 << 12, // A gradient or image function
};

struct LangValueFunction {
	String name; // "translate"
	String signature; // "translate(<length-percentage>, <length-percentage>?)": the arguments the probe used, in words
};

struct LangPropertyValues {
	bool known = false; // The engine has the property.
	bool shorthand = false;
	uint32_t flags = 0;
	Vector<String> keywords; // Keywords the parser takes alone (not the CSS-wide ones), in vocabulary order. Empty for VALUE_ANY_IDENT.
	Vector<String> units; // Units that follow a number: "px", "em", "%", ... in the order of the candidates.
	Vector<LangValueFunction> functions; // Functions the parser takes as (a part of) the value.
	// "auto | none | <length> | <percentage>": the grammar as far as it was learnt, for a doc card.
	String syntax;

	bool has(uint32_t p_flag) const { return (flags & p_flag) != 0; }
};

class LangValues {
public:
	// p_property in lower case (or a custom property: then everything is taken and nothing is known). Never null.
	static const LangPropertyValues &get_property(const String &p_property);
	// A literal name: no String is made at the call, so a reference kept from it does not look dangling to GCC (-Wdangling-reference).
	static const LangPropertyValues &get_property(const char *p_property) { return get_property(String(p_property)); }
	// A value written after the property: does the engine take it? The same test the cascade makes.
	static bool is_valid_value(const String &p_property, const String &p_value);
	// inherit, initial, unset, revert, revert-layer: every property takes them.
	static const Vector<String> &get_css_wide_keywords();
	// The keywords a colour value may be, sorted: the named colours, transparent, currentcolor and the system colours.
	static bool is_color_keyword(const String &p_keyword, Color *r_color = nullptr);
	// Every unit the probe tries, with the kind of value it makes (VALUE_LENGTH, VALUE_ANGLE ...), and what a unit stands for.
	static uint32_t get_unit_kind(const String &p_unit);
	static String get_unit_description(const String &p_unit);
	// The candidate list the keyword probe starts from (the engine's tables, then standard words), for the tests.
	static const Vector<String> &get_keyword_candidates();
	// The units a number may carry as the first argument of a function inside the property's value (rotate(1deg), translate(1px),
	// calc(1px)): learnt the same way, because the unit of an argument is the function's, not the property's.
	static Vector<String> get_function_units(const String &p_property, const String &p_function);
};

} // namespace HtmlUI
