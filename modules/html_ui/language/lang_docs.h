/**************************************************************************/
/*  lang_docs.h                                                           */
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

#include "lang_catalog.h"

#include "core/string/ustring.h"
#include "core/templates/vector.h"

// The words of the hover documentation (task 280): what a CSS property, value, unit, function, pseudo-class, pseudo-element, at-rule,
// HTML element and attribute is, in a sentence or two written for this engine (they are not copied from MDN or any other
// documentation, which is CC-BY-SA), its syntax, and what this engine supports of it. The dialect's own names (`-godot-*`, bind:, on:,
// `godot-slot`) are not described here: LangCatalog has their words, and this reads them from there, so the hover card, completion and
// the generated Web-Types say the same thing. Initial value, inheritance and animation come from properties.json through
// LangDialect::get_property_facts().
//
// Pure: no editor, node or main thread needed. The rows are in lang_docs_data.h.

namespace HtmlUI {

enum LangSupport : uint8_t {
	LANG_SUPPORT_SUPPORTED, // Works as in Chrome.
	LANG_SUPPORT_PARTIAL, // Works, with something missing (the note says what).
	LANG_SUPPORT_UNSUPPORTED, // Ignored: the declaration, rule or element has no effect.
	LANG_SUPPORT_EXTENSION, // A `-godot-*` name: this engine's own.
};

enum LangDocCategory : uint8_t {
	LANG_CATEGORY_LAYOUT,
	LANG_CATEGORY_FLEX_GRID,
	LANG_CATEGORY_PAINTING,
	LANG_CATEGORY_TEXT,
	LANG_CATEGORY_COUNTERS,
	LANG_CATEGORY_ANIMATION,
	LANG_CATEGORY_OTHER,
	LANG_CATEGORY_GODOT,
};

struct LangDocEntry {
	bool found = false;
	String name; // As the documentation names it (the canonical name for an alias).
	String syntax;
	String description;
	LangSupport support = LANG_SUPPORT_SUPPORTED;
	String support_note; // What is missing, for PARTIAL and UNSUPPORTED.
	String doc_url; // The manual page of the topic.
	// Properties only.
	String alias_of; // The property an alias (`word-wrap`) stands for.
	String initial;
	bool inherited = false;
	String animation;
	bool is_shorthand = false;
	Vector<String> longhands;
};

class LangDocs {
public:
	static String support_label(LangSupport p_support);

	// A property by its CSS name (any case, an alias, a `-godot-*` or `-webkit-*` name). For one the engine has not, a row exists when a
	// well known property is ignored (`found` and UNSUPPORTED); `found` is false for a name nobody knows.
	static LangDocEntry get_property(const String &p_name);
	// Every property the documentation has a row for: the engine's (properties.json, aliases included) and the well known ones it ignores.
	static Vector<String> get_documented_properties();
	static bool is_documented_property(const String &p_name);

	// What a keyword means as a value of a property (`flex` of `display`), or in any property (`auto`). p_property may be empty.
	// `found` is false for a keyword with no words: the caller says what property it belongs to instead.
	static LangDocEntry get_keyword(const String &p_property, const String &p_keyword);
	static bool is_global_keyword(const String &p_keyword);

	static LangDocEntry get_unit(const String &p_unit);
	// p_name without the parenthesis, any case (`translateX`).
	static LangDocEntry get_function(const String &p_name);
	// Without the colons, any case: `hover`, `nth-child`, `-godot-gamepad`, `before`, `-webkit-scrollbar`.
	static LangDocEntry get_pseudo_class(const String &p_name);
	static LangDocEntry get_pseudo_element(const String &p_name);
	// Without the `@`.
	static LangDocEntry get_at_rule(const String &p_name);
	static LangDocEntry get_combinator(const String &p_combinator);
	static LangDocEntry get_media_feature(const String &p_name);
	// What a keyword means as the value of a media feature (`dark` of `prefers-color-scheme`, any case, `min-` and `max-` removed), and a
	// word of a media query that is not a feature: a media type (`screen`) or an operator (`and`, `not`). `found` is false for others.
	static LangDocEntry get_media_value(const String &p_feature, const String &p_value);
	static LangDocEntry get_media_word(const String &p_word);
	// An HTML element by its tag (any case): the standard ones, then the dialect's (LangCatalog::get_elements()). A component is the
	// index's to describe.
	static LangDocEntry get_element(const String &p_tag);
	// An attribute, with the element it is on when that matters (`value` of an `li` is not that of an `input`).
	static LangDocEntry get_attribute(const String &p_tag, const String &p_name);
	// The section of the manual's CSS page for a category of property.
	static String get_property_doc_url(LangDocCategory p_category);
	static String get_property_anchor(LangDocCategory p_category);

	// Row names, for tests that every engine name has words.
	static Vector<String> get_documented_functions();
	static Vector<String> get_documented_pseudo_classes();
	static Vector<String> get_documented_pseudo_elements();
	static Vector<String> get_documented_at_rules();
	static Vector<String> get_documented_elements();
	// Every row of the property table in order, a name twice when two rows share it (a test fails then), and the media features.
	static Vector<String> get_documented_property_rows();
	static Vector<String> get_documented_media_features();
};

} // namespace HtmlUI
