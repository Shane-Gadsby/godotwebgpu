/**************************************************************************/
/*  lang_dialect.h                                                        */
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

#include "project_index.h"

namespace HtmlUI {

// One attribute of the dialect as other editors need it: a name, or a pattern that matches many names.
struct LangDialectAttribute {
	String name; // What is written: `bind:text`, `on:click`. For a pattern, a label such as `bind:attr.<name>`.
	String description;
	String doc_url;
	String pattern; // A regular expression for the whole attribute name; empty when `name` is the attribute.
	bool hidden = false; // Matches without being offered in a completion list.
	bool flag = false; // Written without a value (`loop`).
};

struct LangDialectElement {
	String name;
	String description;
	String doc_url;
	Vector<LangDialectAttribute> attributes;
	Vector<String> slots; // A component's <slot name> values; "" is the default slot.
	bool is_component = false;
	String source_file; // A component's template, as a res:// path.
	String script_file; // ... and its script, "" when it has none.
};

struct LangDialectCssItem {
	String name;
	String description;
	String doc_url;
	String pattern; // A regular expression for the whole name; empty when `name` is the item.
	bool arguments = false; // A functional pseudo-class: `:-godot-device(gamepad)`.
};

// Everything the dialect adds to HTML and CSS, read from the tables the engine itself uses and from the project index: what the
// generated files for Rider, WebStorm and VS Code (lang_web_types.h) list. Nothing here is a second copy of a name: the CSS side
// is css_get_supported_properties(), css_property_info(), css_get_pseudo_class_names() and the user agent style sheet, the HTML side
// is LangCatalog and the project's components.
struct LangDialect {
	Vector<LangDialectElement> elements; // The dialect's own elements, then the project's components.
	Vector<LangDialectAttribute> attributes; // For any element: bind:, on:, hold-duration.
	Vector<LangDialectCssItem> properties; // -godot-* and the --theme-* family.
	Vector<LangDialectCssItem> pseudo_classes; // -godot-*, with the functional :-godot-device().
	Vector<LangDialectCssItem> pseudo_elements; // ::-godot-*

	// p_snapshot may be null: then no component is listed.
	static LangDialect build(const Ref<ProjectIndexSnapshot> &p_snapshot);

	// What the engine's property table says about one property (or alias): the one source of "Initial value / Inherited / Animation".
	struct PropertyFacts {
		String canonical_name; // The property an alias stands for.
		String initial;
		bool inherited = false;
		String animation; // "length", "colour", "none", ...
		bool animatable = false;
		bool is_shorthand = false;
		Vector<String> longhands; // A shorthand's longhands, in the table's order (repeated for the sides of a box).
	};
	static bool get_property_facts(const String &p_name, PropertyFacts &r_facts);

	// The text added to a property's words: its initial value, inheritance and how it animates ("Initial value: `none`. ...").
	static String describe_property_facts(const String &p_name);
	// Every ::-godot-<part> the user agent style sheet styles, in the order it first uses them.
	static Vector<String> scan_pseudo_elements(const String &p_style_sheet_text);
};

} // namespace HtmlUI
