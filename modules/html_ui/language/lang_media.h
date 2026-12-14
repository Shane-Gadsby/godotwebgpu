/**************************************************************************/
/*  lang_media.h                                                          */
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
#include "core/templates/vector.h"

// The media features a `@media (` condition may name (task 314), learnt from the engine. A feature the engine does not evaluate makes
// its whole condition false without a word, so offering one would be a trap: every candidate is therefore tried against
// css_media_query_matches() (the function the cascade calls), and only what the engine evaluates is listed. The candidates are the
// standard names of Media Queries 4 and 5 with the words that explain them, plus this engine's own `-godot-*` ones; a candidate the
// engine does not evaluate (`video-dynamic-range`, `nav-controls`) is left out, and so is a value it never answers with. A value is
// tried in a handful of environments, one setting changed at a time, because a discrete feature answers true for a value only in the
// environment that has it.
//
// Pure: no editor, node or main thread needed.

namespace HtmlUI {

struct LangMediaFeature {
	String name; // "prefers-color-scheme"
	String syntax; // "light | dark", "<length>"
	String description;
	// `(name)` alone asks whether the feature is on.
	bool boolean = false;
	// min- and max- prefixes and the range syntax `(width >= 600px)` work: a numeric feature.
	bool ranged = false;
	// The keywords the engine answers with, for a feature that has them.
	Vector<String> values;
	// A feature that is a legacy or vendor spelling: offered after the others.
	bool legacy = false;
};

class LangMedia {
public:
	// The features the engine evaluates, in the order of the candidate list.
	static const Vector<LangMediaFeature> &get_features();
	// The feature a name spells, `min-`/`max-` removed; null when the engine does not evaluate it.
	static const LangMediaFeature *find_feature(const String &p_name);
	// Whether the engine evaluates p_condition, for example "(hover)" (it matches or its negation does). The probe the lists use.
	static bool evaluates(const String &p_condition);
	// Every candidate name tried and not evaluated, for the tests.
	static const Vector<String> &get_rejected_candidates();
};

} // namespace HtmlUI
