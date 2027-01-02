/**************************************************************************/
/*  lang_hover.h                                                          */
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

#include "lang_docs.h"
#include "project_index.h"

// Hover documentation (task 280): what is under the mouse, or at the caret, as a card of words, facts and a support status, built from
// the document (never analysed again), the project index and lang_docs. A card is plain data, so a test reads it and the editor draws
// it (editor/html_code_hover.*); to_bbcode() is what the popup shows and to_plain() is the same as text.
//
// Pure: no editor, node or main thread.

namespace HtmlUI {

enum LangHoverKind : uint8_t {
	LANG_HOVER_NONE,
	LANG_HOVER_PROPERTY, // display, margin, -godot-stylebox, an alias, a property the engine ignores
	LANG_HOVER_CUSTOM_PROPERTY, // --brand, declared or read by var()
	LANG_HOVER_VALUE, // a keyword of a property (flex of display)
	LANG_HOVER_COLOR, // #rgb, a named colour
	LANG_HOVER_UNIT, // 10px, 2fr, 45deg
	LANG_HOVER_FUNCTION, // calc(, rgb(, translateX(
	LANG_HOVER_IMPORTANT, // !important
	LANG_HOVER_CLASS, // .card in a selector, a name in class="..."
	LANG_HOVER_ID, // #main in a selector, id="main", for="main"
	LANG_HOVER_TYPE_SELECTOR, // div, * and a component's tag in a selector
	LANG_HOVER_PSEUDO_CLASS,
	LANG_HOVER_PSEUDO_ELEMENT,
	LANG_HOVER_ATTRIBUTE_SELECTOR, // [href^="http"]
	LANG_HOVER_COMBINATOR, // > + ~
	LANG_HOVER_NESTING, // &
	LANG_HOVER_AT_RULE, // @media
	LANG_HOVER_MEDIA_FEATURE, // min-width in @media (min-width: 600px)
	LANG_HOVER_KEYFRAMES, // the name after @keyframes and in animation-name
	LANG_HOVER_KEYFRAME_SELECTOR, // from, to, 50%
	LANG_HOVER_ELEMENT, // <div>
	LANG_HOVER_COMPONENT, // a project component's tag
	LANG_HOVER_ATTRIBUTE, // class, href, hold-duration
	LANG_HOVER_BINDING, // bind:text
	LANG_HOVER_EVENT, // on:click
	LANG_HOVER_HANDLER, // the method an on: names
	LANG_HOVER_MODEL, // a name of a bind: expression
	LANG_HOVER_SLOT,
	LANG_HOVER_FONT_FAMILY,
	LANG_HOVER_PATH, // a file the text names
	LANG_HOVER_MEDIA_VALUE, // landscape in @media (orientation: landscape)
	LANG_HOVER_MEDIA_WORD, // screen, and, not in a media query
	LANG_HOVER_SCRIPT_TEXT, // anything inside a <script> element
};

struct LangHoverFact {
	String label;
	String value;
};

struct LangHoverCard {
	LangHoverKind kind = LANG_HOVER_NONE;
	LangRange range; // The text the card is about.
	String kind_label; // "CSS property", "Class", "HTML element" ...
	String title; // `display`, `.card`, `<div>`
	String syntax; // `flex | grid | ...`
	String description;
	Vector<LangHoverFact> facts; // Initial value, Inherited, Specificity, Value ...
	bool has_support = false;
	LangSupport support = LANG_SUPPORT_SUPPORTED;
	String support_note;
	String problem; // What the language service found wrong with exactly this: the declaration is ignored, nothing declares it ...
	Vector<String> places; // "res://ui/menu.html:12": where a name is declared and used.
	String doc_url; // The manual page.

	bool is_empty() const { return kind == LANG_HOVER_NONE; }
	// The value of a fact by label, "" when there is none.
	String get_fact(const String &p_label) const;
	// The words as RichTextLabel markup. The colours are the status colours; the rest follows the label's own theme.
	String to_bbcode() const;
	// The same as lines of text, for tests, the tooltip fallback and logs.
	String to_plain() const;
};

struct LangHoverContext {
	Ref<ProjectIndexSnapshot> snapshot; // May be null: no usages, no components.
	// The custom properties var() reads (the project's with this document's own swapped in); null: the snapshot's.
	const StylesheetVariableIndex *variables = nullptr;
};

class LangHover {
public:
	// The card for the character at p_offset (what the mouse is over): empty when it is over white space or text with nothing to say.
	static LangHoverCard at_character(const Ref<LangDocument> &p_document, int p_offset, const LangHoverContext &p_context = LangHoverContext());
	// The card for a caret position (Ctrl+F1): the token the caret is in or touches.
	static LangHoverCard at_caret(const Ref<LangDocument> &p_document, int p_offset, const LangHoverContext &p_context = LangHoverContext());

	// (ids, classes and attributes and pseudo-classes, types and pseudo-elements) of the selector text p_selector; false when it does not parse.
	static bool get_specificity(const String &p_selector, int r_parts[3]);
	static String format_specificity(const int p_parts[3]);
	// The manual page of the hover documentation.
	static String get_docs_url();

private:
	static LangHoverCard _build(const Ref<LangDocument> &p_document, int p_offset, bool p_caret, const LangHoverContext &p_context);
};

} // namespace HtmlUI
