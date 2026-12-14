/**************************************************************************/
/*  css_counter_style.h                                                   */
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

#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

// CSS Counter Styles Level 3: the @counter-style rule, the predefined styles, symbols(), and the text a counter style makes of a
// number. A style is named by a ComputedStyle::list_style_type / ContentItem::style value (a keyword id, or one of the kinds below)
// plus a reference string; CounterStyles turns that into text.

namespace HtmlUI {

struct TokenReader;

// list-style-type and counter() values past the keyword ids of kw_list_style_type (0 to 14).
enum : uint8_t {
	LIST_STYLE_NAMED = 15, // A counter style by name (a predefined style without a keyword id, or the author's own); the name is the reference.
	LIST_STYLE_STRING = 16, // list-style-type: "text"; the text is the reference. Not a counter style: no counter, no prefix or suffix.
	LIST_STYLE_SYMBOLS = 17, // symbols(...); the reference is its serialisation.
	LIST_STYLE_NONE = 4, // The keyword `none`.
};

struct CounterRange {
	int64_t lower = 0;
	int64_t upper = 0;
};

static const int64_t COUNTER_INFINITE_LOW = INT64_MIN;
static const int64_t COUNTER_INFINITE_HIGH = INT64_MAX;

// The descriptors of a counter style. As parsed, `has_*` says which the rule gave (an extending style takes the rest from the
// style it extends); a resolved style (what CounterStyles looks up) never has system EXTENDS.
struct CounterStyleDef {
	enum System : uint8_t {
		SYS_CYCLIC,
		SYS_NUMERIC,
		SYS_ALPHABETIC,
		SYS_SYMBOLIC,
		SYS_ADDITIVE,
		SYS_FIXED,
		SYS_EXTENDS,
		SYS_CHINESE, // simp/trad-chinese-informal/formal: `variant` picks one. No descriptor can say these.
		SYS_ETHIOPIC, // ethiopic-numeric
		SYS_KOREAN, // korean-hangul-formal, korean-hanja-informal, korean-hanja-formal: `variant` 0, 1, 2.
		SYS_ARMENIAN, // armenian and upper-armenian (variant 0), lower-armenian (variant 1): Chrome's marked ten-thousands past 9999.
		SYS_HEBREW, // hebrew: thousands as a numeral and a geresh, to 999999, and "\u05D0\u05E4\u05E1" for 0.
	};
	struct Tuple {
		int64_t weight = 0;
		String symbol;
	};

	System system = SYS_SYMBOLIC;
	int64_t fixed_first = 1;
	String extends_name; // SYS_EXTENDS only.
	int variant = 0; // SYS_CHINESE: 0 simp informal, 1 simp formal, 2 trad informal, 3 trad formal. SYS_KOREAN, SYS_ARMENIAN: see above.
	Vector<String> symbols;
	Vector<Tuple> additive; // Weights strictly descending.

	bool has_negative = false;
	String negative_prefix = "-";
	String negative_suffix;
	bool has_prefix = false;
	String prefix;
	bool has_suffix = false;
	String suffix = ". ";
	bool has_range = false; // false: auto
	Vector<CounterRange> range;
	bool has_pad = false;
	int64_t pad_length = 0;
	String pad_symbol;
	bool has_fallback = false;
	String fallback = "decimal";
	bool has_speak_as = false;
	String speak_as = "auto";
};

// Reads an @counter-style rule's descriptors. False when the rule is invalid (a name that cannot be defined, symbols a system
// cannot use); an invalid descriptor on its own is dropped, like Chrome does.
bool css_counter_style_parse_rule(const CssRule &p_rule, String &r_name, CounterStyleDef &r_def, bool p_predefined = false);

// A counter style argument at the reader: a keyword, a custom name, symbols(...), and with p_allow_string a string (list-style-type
// only). Sets the kind (as ComputedStyle::list_style_type) and the reference string. Consumes what it reads.
bool css_parse_counter_style_ref(TokenReader &r_reader, bool p_allow_string, uint8_t &r_kind, String &r_ref);
// The name CounterStyles looks a reference up by ("lower-roman" for keyword id 7, the reference of a NAMED or SYMBOLS one).
String css_counter_style_ref_name(uint8_t p_kind, const String &p_ref);
// The reference as CSS text (a keyword, a name, a quoted string, symbols(...)).
String css_counter_style_ref_text(uint8_t p_kind, const String &p_ref);

class CounterStyles {
public:
	// The predefined styles; the engine's own set (the author's @counter-style rules over them) is looked up through it.
	static const CounterStyles &predefined();

	void clear();
	// An @counter-style rule, in order: a later rule of the same name replaces an earlier one.
	void add_rule(const CssRule &p_rule);
	bool is_empty() const { return defs.is_empty(); }

	// A resolved style by name, or null. Predefined names match without regard to case; symbols(...) text is parsed once.
	const CounterStyleDef *find(const String &p_name) const;

	// counter(): the number in the style (prefix and suffix left out). An unknown style is decimal.
	String representation(const String &p_name, int64_t p_value) const;
	// A list marker: prefix, representation, suffix.
	String marker_text(const String &p_name, int64_t p_value) const;
	// The same for a style the caller already holds.
	String representation(const CounterStyleDef *p_style, int64_t p_value, int p_depth = 0) const;
	// What a screen reader announces for a marker of the style, from its speak-as descriptor: "bullet" (bullets), the number (numbers), the
	// marker as it is written (words), its characters one by one (spell-out), or the value in another style (<counter-style-name>, with a
	// loop or an unknown name counting as auto). Empty for auto and for a style that is not there: the marker text is then what is read,
	// as Chrome 159 exposes it (it ignores speak-as altogether).
	String spoken_text(const String &p_name, int64_t p_value) const;

	explicit CounterStyles(bool p_predefined = false);

private:
	HashMap<String, CounterStyleDef> defs; // As written (names are case-sensitive).
	mutable HashMap<String, CounterStyleDef> resolved;
	mutable HashMap<String, CounterStyleDef> symbols_cache;
	bool predefined_set = false;

	const CounterStyles *base() const; // The predefined styles, unless this is that set.
	const CounterStyleDef *find_exact(const String &p_name) const;
	bool resolve(const String &p_name, CounterStyleDef &r_out, Vector<String> &r_chain) const;
	bool generate(const CounterStyleDef &p_style, int64_t p_value, String &r_out) const;
	void build_predefined();
};

} // namespace HtmlUI
