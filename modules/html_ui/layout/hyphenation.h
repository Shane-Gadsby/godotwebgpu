/**************************************************************************/
/*  hyphenation.h                                                         */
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

#include "core/string/ustring.h"
#include "core/templates/local_vector.h"

// hyphens: auto. Where a word may be hyphenated, from Liang's patterns (the TeX hyph-utf8 ones; layout/hyphenation/ ships American
// and British English, other languages are registered at run time). The rules are Chrome's (Blink's Hyphenation over Minikin's
// hyphenator): the word is what lies between two break opportunities less leading spaces and opening punctuation and trailing
// spaces, punctuation and controls; it must be made of letters of the dictionary, be at least five characters (or as the limits
// ask), keep two characters before the hyphen and three (or the limits' more) after it; and in English a capitalised word is not
// hyphenated.

namespace HtmlUI {

struct HyphenationLimits {
	// hyphenate-limit-chars: the shortest word, the most letters kept before and after the hyphen. 0 is auto.
	int word = 0;
	int before = 0;
	int after = 0;
};

class Hyphenation {
public:
	// Registers the patterns of a language (a hyph-utf8 `*.pat.txt`: one pattern a line, digits between the letters, `.` where a word
	// begins or ends, `%` comments), replacing what was registered for it. p_language is a language tag as lang takes it.
	static void register_patterns(const String &p_language, const String &p_patterns);
	// Forgets the registered languages (the built-in ones stay).
	static void clear_registered();
	// Whether text in this language (a lang attribute value) can be hyphenated: it has a dictionary, registered, from the project
	// setting html_ui/text/hyphenation_dictionaries, or built in.
	static bool has_dictionary(const String &p_language);
	// The offsets into p_text, ascending, where the run [p_begin, p_end) of it (the text between two break opportunities, spaces
	// at its end included) may be broken with a hyphen. p_language must have a dictionary.
	static void hyphenate_run(const String &p_language, const String &p_text, int p_begin, int p_end, const HyphenationLimits &p_limits, LocalVector<int> &r_points);
	// The offsets at which p_word (letters only, lower or upper case) may be hyphenated, from the patterns alone: 0 < offset < length.
	// For tests.
	static void hyphenate_word(const String &p_language, const String &p_word, LocalVector<int> &r_points);
};

} // namespace HtmlUI
