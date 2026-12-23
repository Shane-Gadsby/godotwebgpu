/**************************************************************************/
/*  style_complete.h                                                      */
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

#include "../language/lang_completion.h"

#include "core/templates/vector.h"

namespace HtmlUI {

// One line of the list the Styles pane offers while a declaration is typed, as the browsers' dev tools do: a property name for the name
// field, a keyword, function or `var(--name)` for the value field.
struct StyleSuggestion {
	String label; // Shown.
	String insert; // What replaces the typed word.
	String detail; // A few words (a custom property's value, "property"); shown on the right.
	bool has_color = false; // A swatch: a colour keyword, a custom property that is a colour.
	Color color;
};

struct StyleSuggestions {
	int replace_from = 0; // Where, in the text the field held up to the caret, the typed word begins: what an accepted item replaces.
	Vector<StyleSuggestion> items; // Best first, only the ones that start with the typed word (a word of nothing offers everything).
};

// Completion for the Styles pane, from the language service's own tables (language/lang_completion.h): the same list the Source view
// offers at that place, so the two cannot disagree. Pure; p_snapshot may be null (the engine's tables only: no project names).
class StyleComplete {
public:
	// p_typed: the text of the name field up to the caret.
	static StyleSuggestions for_name(const String &p_typed, const Ref<ProjectIndexSnapshot> &p_snapshot);
	// p_typed: the text of the value field up to the caret, p_property the declaration's name.
	static StyleSuggestions for_value(const String &p_property, const String &p_typed, const Ref<ProjectIndexSnapshot> &p_snapshot);
};

} // namespace HtmlUI
