/**************************************************************************/
/*  lang_completion.h                                                     */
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
#include "lang_snippet.h"
#include "project_index.h"

#include "core/math/color.h"

namespace HtmlUI {

// Context aware completion of .html and .css text (task 275): what to offer at a caret, from the language service's position query
// (language/lang_query.cpp), the engine's own tables (properties, pseudo-classes, units and values, learnt through lang_values.h) and
// the project index (classes, ids, custom properties, keyframes, fonts, components and the handlers and members of scripts). It owns
// no list of the project's names and no list of the dialect's; the few lists it has are standard HTML and CSS words (tags, attributes,
// at-rule names), kept as candidates the engine confirms where it can. Pure: no editor, no node, any thread.

enum LangCompletionKind : uint8_t {
	COMPLETION_PROPERTY, // margin
	COMPLETION_VALUE, // a keyword: flex, auto
	COMPLETION_UNIT, // px
	COMPLETION_FUNCTION, // calc(
	COMPLETION_COLOR, // a named colour, with its swatch
	COMPLETION_CLASS,
	COMPLETION_ID,
	COMPLETION_CUSTOM_PROPERTY, // --ink, with its value (a swatch when it is a colour)
	COMPLETION_TAG, // a standard element
	COMPLETION_DIALECT_TAG, // godot-slot, lottie
	COMPLETION_COMPONENT, // a project component's tag
	COMPLETION_ATTRIBUTE, // class, href
	COMPLETION_BINDING, // bind:text
	COMPLETION_EVENT, // on:click
	COMPLETION_HANDLER, // a func of a script
	COMPLETION_MEMBER, // a variable, constant or signal of a script
	COMPLETION_ROW_VARIABLE, // the item of an enclosing bind:for
	COMPLETION_KEYWORD, // true, false, in ...
	COMPLETION_PSEUDO_CLASS,
	COMPLETION_PSEUDO_ELEMENT,
	COMPLETION_AT_RULE,
	COMPLETION_KEYFRAMES,
	COMPLETION_FONT,
	COMPLETION_PATH,
	COMPLETION_SLOT,
	COMPLETION_ACTION, // an input action
	COMPLETION_EMMET, // an Emmet abbreviation, with what it expands to (task 284)
	COMPLETION_TEMPLATE, // a live template
	COMPLETION_MEDIA_FEATURE, // prefers-color-scheme, min-width (task 314)
	COMPLETION_METHOD, // a method of the object a path names (task 314)
	COMPLETION_KIND_COUNT,
};

const char *lang_completion_kind_name(LangCompletionKind p_kind);

struct LangCompletionItem {
	LangCompletionKind kind = COMPLETION_VALUE;
	String label; // Shown, and what the typed text is matched against.
	String insert; // Replaces what was typed.
	String detail; // A few words: the type of a value, where a name comes from, the signature of a function.
	String documentation; // A paragraph for the doc card; may be empty.
	bool has_color = false; // A swatch: a colour keyword, a custom property that is a colour.
	Color color;
	int rank = 0; // Lower is offered first when nothing typed separates two items.
	// An Emmet abbreviation or a live template: confirming it inserts `snippet` (its fields are stepped with Tab) instead of `insert`,
	// which is then only a key that tells the items apart.
	bool is_snippet = false;
	LangSnippet snippet;
};

struct LangCompletionEnvironment {
	// Project data that is not in the index. The editor fills what it can; a test fills what it checks.
	Vector<String> input_actions;
	Vector<String> files; // res:// paths a href, src or url() may name.
	// The live templates in force (the built-in ones and the project's own); empty offers none.
	Vector<LangTemplate> templates;
	// Ctrl+J: only the live templates of the place, whatever has been typed.
	bool templates_only = false;
};

struct LangCompletionResult {
	LangContext context = CONTEXT_NONE;
	// The typed part [replace.begin, caret): what the items are matched against and what an inserted item replaces. `word` is the
	// whole word the caret is in (through its end), what a replacing confirmation (Tab) overwrites.
	LangRange replace;
	LangRange word;
	Vector<LangCompletionItem> items;
	// Whether the popup may open by itself at this caret (a word being typed, or the character that asks for a list); with
	// p_forced the items are there whatever the caret.
	bool automatic = false;
	// "12 items a b c ...": for test messages.
	String describe() const;
};

// p_snapshot may be null (no project: only the engine's tables answer). p_forced is Ctrl+Space: the list is made even where nothing has
// been typed. The result's items are unfiltered by what was typed except where a context offers different lists for different prefixes
// (a `.` offers classes, a `:` pseudo-classes); the editor's popup does the matching.
LangCompletionResult lang_complete(const LangDocument &p_document, int p_offset, const Ref<ProjectIndexSnapshot> &p_snapshot, const LangCompletionEnvironment &p_env, bool p_forced);

// The standard words the HTML side offers (for the tests that check them against the engine).
Vector<String> lang_get_standard_tags();
// The built-in attribute lists as "tag attribute" pairs (a global attribute has the tag `*`); an attribute written without a value is
// listed with its plain name.
Vector<String> lang_get_standard_attributes();
// The file extensions an attribute offers first for each kind of file (`image`, `style sheet`, `page`, `video`, `audio`, `animation`,
// `text track`), space separated.
String lang_get_file_extensions(const String &p_kind);

} // namespace HtmlUI
