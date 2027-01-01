/**************************************************************************/
/*  css_style_sheet.h                                                     */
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

#include "../css/css_types.h"
#include "../dom/html_limits.h"

#include "core/io/resource.h"

// A `.css` file as a text resource. The parsed CssStyleSheetData is kept next to the source and rebuilt whenever the
// source changes; `changed` is emitted afterwards so every HtmlView using the sheet re-applies it.
class CssStyleSheet : public Resource {
	GDCLASS(CssStyleSheet, Resource);

	// One parse of one text. The sheets that views make from text (<style>, add_stylesheet_string(), a sandboxed .css file) share it
	// while they have the same text and caps and were never edited (task 923): an edit parses into a block of the sheet's own.
	struct Parsed : public RefCounted {
		HtmlUI::CssStyleSheetData data;
		uint32_t shared_hash = 0;
		bool shared = false; // listed where other sheets find it: nothing may write to `data`
		~Parsed();
	};
	String source;
	mutable Ref<Parsed> parsed;
	Ref<Parsed> retired; // the shared parse this sheet stopped using: a view's style engine may point into it until the view hands its sheets over again
	mutable bool data_valid = false;
	bool has_limits = false; // Set by the view that made the sheet (<style>, add_stylesheet_string()): its caps, not the project's.
	HtmlUI::Limits limits;
	Ref<RefCounted> theme_cache; // What a Theme made of this sheet last time (theme/theme_stylesheet.cpp), freed with the sheet.

	bool keep_previous = true; // a parse keeps the rules it replaces, for the views that restyle only what the changed rules reach (task 688)
	void _parse() const;
	Ref<Parsed> _own_parse() const;

protected:
	static void _bind_methods();

public:
	// Set on a confined mod's component sheet (view/html_component.cpp): its rules apply inside that component only.
	StringName confine_tag;
	// A confined mod's sheet from HtmlMod::add_style_sheets() (task 937): the mod and its component tags. The view sets confine_tag
	// from these each time it gathers its sheets, as the mod's own pages are not confined.
	String confine_mod;
	Vector<StringName> confine_tags;

	~CssStyleSheet();
	void set_source(const String &p_source);
	void set_limits(const HtmlUI::Limits &p_limits); // Before set_source(): the caps the sheet is parsed under.
	String get_source() const { return source; }
	static uint64_t get_parse_count_for_test(); // every parse of any sheet so far (tests count the ones an edit causes)

	// A view's second sheet with the same text takes a parse of its own: what is looked up by the parse (the styles inspector, an edit) tells them apart.
	void unshare();
	// The parsed sheet. The reference stays valid until the source changes (the engine is told through `changed`).
	const HtmlUI::CssStyleSheetData &get_data() const;
	// What get_data() lives in. A list of a view's sheets holds it (StyleSheetEntry::owner) rather than the resource: a file
	// that is dropped and loaded again must be read again, not found in the resource cache.
	Ref<RefCounted> get_data_owner() const {
		get_data();
		return parsed;
	}
	PackedStringArray get_errors() const;

	Ref<RefCounted> get_theme_cache() const { return theme_cache; }
	void set_theme_cache(const Ref<RefCounted> &p_cache) { theme_cache = p_cache; }
};
