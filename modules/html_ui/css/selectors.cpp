/**************************************************************************/
/*  selectors.cpp                                                         */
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

#include "css_types.h"
#include "selector_parser.h"

#include "core/error/error_macros.h"
#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/string/char_utils.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

// Selectors Level 4: parsing from CSS tokens, specificity (section 17), and right-to-left matching against the Dom.
// The nesting selector of CSS Nesting 1 is resolved while parsing: '&' becomes :is(<parent selectors>), so nothing
// downstream needs to know about nesting.

// An attribute name the matcher writes itself (lower case): made once, and not read for capital letters at every test.
#define SEL_ATTR(m_name) ([]() -> const AttrName & { static const AttrName name(m_name); return name; }())

namespace HtmlUI {

// Owns the SelectorList a SimpleSelector::argument() points to.
class CssSelectorListHolder : public SelectorExtra {
public:
	SelectorList list;
	CssSelectorListHolder() { list_ptr = &list; }
};

namespace {

// ---- Parsing ----

static _FORCE_INLINE_ bool _is_closer(CssTokenType p_type) {
	return p_type == CSS_TOKEN_CLOSE_CURLY || p_type == CSS_TOKEN_CLOSE_SQUARE || p_type == CSS_TOKEN_CLOSE_PAREN;
}

static _FORCE_INLINE_ bool _is_opener(CssTokenType p_type) {
	return p_type == CSS_TOKEN_OPEN_CURLY || p_type == CSS_TOKEN_OPEN_SQUARE || p_type == CSS_TOKEN_OPEN_PAREN || p_type == CSS_TOKEN_FUNCTION;
}

static _FORCE_INLINE_ CssTokenType _closer_of(CssTokenType p_open) {
	return p_open == CSS_TOKEN_OPEN_CURLY ? CSS_TOKEN_CLOSE_CURLY : (p_open == CSS_TOKEN_OPEN_SQUARE ? CSS_TOKEN_CLOSE_SQUARE : CSS_TOKEN_CLOSE_PAREN);
}

static uint32_t _pack_specificity(uint32_t a, uint32_t b, uint32_t c) {
	return (MIN(a, 1023u) << 20) | (MIN(b, 1023u) << 10) | MIN(c, 1023u);
}

static uint32_t _max_specificity(const SelectorList *p_list) {
	uint32_t m = 0;
	if (p_list) {
		for (const Selector &s : p_list->selectors) {
			m = MAX(m, s.specificity);
		}
	}
	return m;
}

static bool _is_nth_pseudo(PseudoClass p_pseudo) {
	return p_pseudo == PSEUDO_NTH_CHILD || p_pseudo == PSEUDO_NTH_LAST_CHILD || p_pseudo == PSEUDO_NTH_OF_TYPE || p_pseudo == PSEUDO_NTH_LAST_OF_TYPE;
}

static thread_local int32_t g_selector_complexity_limit = 0;
static thread_local int32_t g_selector_complexity_hit = 0; // the limit the last parse failed on, 0 when it failed for another reason

// The number of simple selectors of a selector, arguments included; stops counting once it passes p_cap (a nesting selector can
// make the full count exponential).
static int32_t _selector_complexity(const SelectorList &p_list, int32_t p_cap, int p_depth = 0) {
	int32_t total = 0;
	for (const Selector &sel : p_list.selectors) {
		for (const CompoundSelector &c : sel.compounds) {
			for (const SimpleSelector &s : c.simple) {
				total++;
				if (s.argument() && p_depth < 32) {
					total += _selector_complexity(*s.argument(), p_cap - total, p_depth + 1);
				}
				if (total > p_cap) {
					return total;
				}
			}
		}
	}
	return total;
}

// The compounds of the selector being parsed, on a stack this thread keeps: a nested selector (in an :is()) builds above the ones its outer
// selector has, and the blocks of the simple selectors stay for the next selector, so a parsed selector makes the one block it keeps and no other.
// A compound is a pointer, so taking another never moves one a caller holds.
struct BuildPool {
	LocalVector<CompoundBuild *> items;
	uint32_t used = 0;
	~BuildPool() {
		for (CompoundBuild *c : items) {
			memdelete(c);
		}
	}
	CompoundBuild *acquire() {
		if (used == items.size()) {
			items.push_back(memnew(CompoundBuild));
		}
		CompoundBuild *c = items[used++];
		c->combinator = COMBINATOR_NONE;
		return c;
	}
	void release_to(uint32_t p_base) {
		for (uint32_t i = p_base; i < used; i++) {
			items[i]->simple.clear();
		}
		used = p_base;
	}
};

static BuildPool &_build_pool() {
	static thread_local BuildPool pool;
	return pool;
}

class SelectorParser {
	const CssToken *T;
	int i;
	int end;
	const SelectorList *parent; // Non-null inside a style rule: '&' and relative selectors refer to it.
	Ref<CssSelectorListHolder> parent_holder;
	int nesting_count = 0; // '&' met so far, in this parser and the ones it spawned for arguments.
	bool relative = false; // Parsing a :has() argument: each selector may start with a combinator, relative to the anchor.
	bool in_has = false; // Inside a :has() argument (at any depth): :has() cannot nest.
	int argument_depth = 0; // :is(:is(:is(...))): how many parsers deep this one is.
	bool in_argument = false; // Parsing the argument of :is(), :where(), :not() and the like: its selectors are not relative to the parent rule (only an explicit '&' is).
	static constexpr int MAX_ARGUMENT_DEPTH = 16;
	bool user_action_only = false; // The compound being parsed holds a `::-webkit-*` part: Chrome accepts only the user action pseudo-classes after it.

	_FORCE_INLINE_ bool at_end() const { return i >= end; }

	void skip_ws() {
		while (i < end && T[i].type == CSS_TOKEN_WHITESPACE) {
			i++;
		}
	}

	_FORCE_INLINE_ bool is_delim(int p_index, char32_t p_c) const {
		return p_index < end && T[p_index].type == CSS_TOKEN_DELIM && T[p_index].value.length() == 1 && T[p_index].value[0] == p_c;
	}

	// The token that closes the FUNCTION/( at p_open, or -1.
	int find_close(int p_open) const {
		LocalVector<CssTokenType> expected;
		expected.push_back(_closer_of(T[p_open].type));
		for (int j = p_open + 1; j < end; j++) {
			const CssTokenType type = T[j].type;
			if (_is_opener(type)) {
				expected.push_back(_closer_of(type));
			} else if (_is_closer(type) && type == expected[expected.size() - 1]) {
				expected.resize(expected.size() - 1);
				if (expected.is_empty()) {
					return j;
				}
			}
		}
		return -1;
	}

	int next_top_level_comma(int p_from) const {
		LocalVector<CssTokenType> expected;
		for (int j = p_from; j < end; j++) {
			const CssTokenType type = T[j].type;
			if (expected.is_empty() && type == CSS_TOKEN_COMMA) {
				return j;
			}
			if (_is_opener(type)) {
				expected.push_back(_closer_of(type));
			} else if (_is_closer(type) && !expected.is_empty() && type == expected[expected.size() - 1]) {
				expected.resize(expected.size() - 1);
			}
		}
		return end;
	}

	Ref<CssSelectorListHolder> get_parent_holder() {
		if (parent_holder.is_null()) {
			parent_holder.instantiate();
			parent_holder->list = *parent;
		}
		return parent_holder;
	}

	SimpleSelector make_nesting_simple() {
		SimpleSelector simple;
		simple.type = SEL_PSEUDO_CLASS;
		if (parent) {
			Ref<CssSelectorListHolder> holder = get_parent_holder();
			simple.pseudo = PSEUDO_IS;
			simple.set_extra(holder);
			nesting_count++;
		} else {
			simple.pseudo = PSEUDO_SCOPE;
		}
		return simple;
	}

	// A number of an An+B, kept inside +-INT32_MAX (a larger one is no more reachable than that one: no element has that many
	// siblings), so that the matching below never overflows and negating it is safe. A double outside int32 is undefined to cast.
	static int32_t _anb_clamp(double p_number) {
		if (!(p_number < (double)INT32_MAX)) {
			return INT32_MAX;
		}
		if (!(p_number > -(double)INT32_MAX)) {
			return -INT32_MAX;
		}
		return (int32_t)p_number;
	}

	// An+B (Syntax 3 section 6) over tokens [p_begin, p_end).
	bool parse_anb(int p_begin, int p_end, int32_t &r_a, int32_t &r_b) const {
		struct Part {
			const CssToken *token;
			bool space_before;
		};
		LocalVector<Part> parts;
		bool space = false;
		for (int j = p_begin; j < p_end; j++) {
			if (T[j].type == CSS_TOKEN_WHITESPACE) {
				space = true;
			} else {
				parts.push_back({ &T[j], space });
				space = false;
			}
		}
		if (parts.is_empty()) {
			return false;
		}
		uint32_t k = 0;
		const CssToken &first = *parts[0].token;
		String rest; // What follows the 'n' in an ident or dimension unit, lower-case.
		int32_t sign = 1;
		bool n_form = false;

		if (first.type == CSS_TOKEN_IDENT) {
			const String v = first.value.to_lower();
			if (v == "even" || v == "odd") {
				if (parts.size() != 1) {
					return false;
				}
				r_a = 2;
				r_b = v == "odd" ? 1 : 0;
				return true;
			}
			String s = v;
			if (s.begins_with("-")) {
				sign = -1;
				s = s.substr(1);
			}
			if (!s.begins_with("n")) {
				return false;
			}
			r_a = sign;
			rest = s.substr(1);
			n_form = true;
			k = 1;
		} else if (first.type == CSS_TOKEN_DELIM && first.value == "+") {
			if (parts.size() < 2 || parts[1].space_before || parts[1].token->type != CSS_TOKEN_IDENT) {
				return false;
			}
			const String v = parts[1].token->value.to_lower();
			if (!v.begins_with("n")) {
				return false;
			}
			r_a = 1;
			rest = v.substr(1);
			n_form = true;
			k = 2;
		} else if (first.type == CSS_TOKEN_NUMBER) {
			if (!first.number_is_integer || parts.size() != 1) {
				return false;
			}
			r_a = 0;
			r_b = _anb_clamp(first.number);
			return true;
		} else if (first.type == CSS_TOKEN_DIMENSION) {
			if (!first.number_is_integer || !first.value.begins_with("n")) {
				return false;
			}
			r_a = _anb_clamp(first.number);
			rest = first.value.substr(1);
			n_form = true;
			k = 1;
		}
		if (!n_form) {
			return false;
		}

		if (rest.is_empty()) {
			// "n" then an optional signed B.
			if (k == parts.size()) {
				r_b = 0;
				return true;
			}
			const CssToken &t = *parts[k].token;
			if ((t.type == CSS_TOKEN_DELIM && (t.value == "+" || t.value == "-")) && k + 2 == parts.size()) {
				const CssToken &num = *parts[k + 1].token;
				if (num.type != CSS_TOKEN_NUMBER || !num.number_is_integer || num.value.begins_with("+") || num.value.begins_with("-")) {
					return false;
				}
				r_b = _anb_clamp(num.number) * (t.value == "-" ? -1 : 1);
				return true;
			}
			if (t.type == CSS_TOKEN_NUMBER && t.number_is_integer && (t.value.begins_with("+") || t.value.begins_with("-")) && k + 1 == parts.size()) {
				r_b = _anb_clamp(t.number);
				return true;
			}
			return false;
		}
		if (rest == "-") {
			// "n-" then an unsigned B.
			if (k + 1 != parts.size()) {
				return false;
			}
			const CssToken &num = *parts[k].token;
			if (num.type != CSS_TOKEN_NUMBER || !num.number_is_integer || num.value.begins_with("+") || num.value.begins_with("-")) {
				return false;
			}
			r_b = -_anb_clamp(num.number);
			return true;
		}
		if (rest.begins_with("-") && rest.length() > 1 && k == parts.size()) {
			const String digits = rest.substr(1);
			for (int d = 0; d < digits.length(); d++) {
				if (digits[d] < '0' || digits[d] > '9') {
					return false;
				}
			}
			r_b = -_anb_clamp(digits.to_float());
			return true;
		}
		return false;
	}

	bool parse_selector_argument(int p_begin, int p_end, bool p_forgiving, SimpleSelector &r_simple) {
		if (argument_depth >= MAX_ARGUMENT_DEPTH) {
			return false;
		}
		SelectorParser sub(T, p_begin, p_end, parent);
		sub.in_has = in_has;
		sub.in_argument = true;
		sub.argument_depth = argument_depth + 1;
		Ref<CssSelectorListHolder> holder;
		holder.instantiate();
		if (!sub.parse_list(holder->list, p_forgiving)) {
			return false;
		}
		if (!p_forgiving && holder->list.selectors.is_empty()) {
			return false;
		}
		r_simple.set_extra(holder);
		nesting_count += sub.nesting_count;
		return true;
	}

	// The relative selector list of :has(): unforgiving, no pseudo-elements, no nested :has().
	bool parse_has_argument(int p_begin, int p_end, SimpleSelector &r_simple) {
		if (in_has) {
			return false;
		}
		SelectorParser sub(T, p_begin, p_end, parent);
		sub.relative = true;
		sub.in_has = true;
		Ref<CssSelectorListHolder> holder;
		holder.instantiate();
		if (!sub.parse_list(holder->list, false) || holder->list.selectors.is_empty()) {
			return false;
		}
		for (const Selector &sel : holder->list.selectors) {
			if (sel.pseudo_element != PSEUDO_ELEMENT_NONE) {
				return false;
			}
		}
		r_simple.set_extra(holder);
		nesting_count += sub.nesting_count;
		return true;
	}

	bool parse_attribute(CompoundBuild &r_compound) {
		// T[i] is '['.
		int j = i + 1;
		const int limit = end;
		auto skip = [&]() {
			while (j < limit && T[j].type == CSS_TOKEN_WHITESPACE) {
				j++;
			}
		};
		skip();
		if (j >= limit || T[j].type != CSS_TOKEN_IDENT) {
			return false;
		}
		SimpleSelector simple;
		simple.type = SEL_ATTRIBUTE;
		simple.name = StringName(T[j].value.to_lower());
		j++;
		skip();
		if (j >= limit) {
			return false;
		}
		if (T[j].type == CSS_TOKEN_CLOSE_SQUARE) {
			simple.attr_op = ATTR_EXISTS;
			r_compound.simple.push_back(simple);
			i = j + 1;
			return true;
		}
		if (is_delim(j, '=')) {
			simple.attr_op = ATTR_EQUALS;
			j++;
		} else if (j + 1 < limit && is_delim(j + 1, '=')) {
			if (is_delim(j, '~')) {
				simple.attr_op = ATTR_INCLUDES;
			} else if (is_delim(j, '|')) {
				simple.attr_op = ATTR_DASH_MATCH;
			} else if (is_delim(j, '^')) {
				simple.attr_op = ATTR_PREFIX;
			} else if (is_delim(j, '$')) {
				simple.attr_op = ATTR_SUFFIX;
			} else if (is_delim(j, '*')) {
				simple.attr_op = ATTR_SUBSTRING;
			} else {
				return false;
			}
			j += 2;
		} else {
			return false;
		}
		skip();
		if (j >= limit || (T[j].type != CSS_TOKEN_IDENT && T[j].type != CSS_TOKEN_STRING)) {
			return false;
		}
		simple.set_value(T[j].value);
		j++;
		skip();
		if (j < limit && T[j].type == CSS_TOKEN_IDENT) {
			const String flag = T[j].value.to_lower();
			if (flag == "i") {
				simple.case_insensitive = true;
			} else if (flag != "s") {
				return false;
			}
			j++;
			skip();
		}
		if (j >= limit || T[j].type != CSS_TOKEN_CLOSE_SQUARE) {
			return false;
		}
		r_compound.simple.push_back(simple);
		i = j + 1;
		return true;
	}

	static bool pseudo_element_by_name(const String &p_name, PseudoElement &r_out) {
		if (p_name == "before") {
			r_out = PSEUDO_ELEMENT_BEFORE;
		} else if (p_name == "after") {
			r_out = PSEUDO_ELEMENT_AFTER;
		} else if (p_name == "placeholder") {
			r_out = PSEUDO_ELEMENT_PLACEHOLDER;
		} else if (p_name == "selection") {
			r_out = PSEUDO_ELEMENT_SELECTION;
		} else if (p_name == "search-text") {
			r_out = PSEUDO_ELEMENT_SEARCH_TEXT;
		} else if (p_name == "marker") {
			r_out = PSEUDO_ELEMENT_MARKER;
		} else if (p_name == "backdrop") {
			r_out = PSEUDO_ELEMENT_BACKDROP;
		} else if (p_name == "details-content") {
			r_out = PSEUDO_ELEMENT_DETAILS_CONTENT;
		} else if (p_name == "first-line") {
			r_out = PSEUDO_ELEMENT_FIRST_LINE;
		} else if (p_name == "first-letter") {
			r_out = PSEUDO_ELEMENT_FIRST_LETTER;
		} else if (p_name == "-webkit-scrollbar") {
			r_out = PSEUDO_ELEMENT_SCROLLBAR;
		} else if (p_name == "-webkit-scrollbar-thumb") {
			r_out = PSEUDO_ELEMENT_SCROLLBAR_THUMB;
		} else if (p_name == "-webkit-scrollbar-track" || p_name == "-webkit-scrollbar-track-piece") {
			r_out = PSEUDO_ELEMENT_SCROLLBAR_TRACK;
		} else if (p_name == "-webkit-scrollbar-button") {
			r_out = PSEUDO_ELEMENT_SCROLLBAR_BUTTON;
		} else if (p_name == "-webkit-scrollbar-corner") {
			r_out = PSEUDO_ELEMENT_SCROLLBAR_CORNER;
		} else if (p_name == "-webkit-input-placeholder" || p_name == "-moz-placeholder" || p_name == "-ms-input-placeholder") {
			r_out = PSEUDO_ELEMENT_PLACEHOLDER;
		} else {
			return false;
		}
		return true;
	}

	// The parts of form controls (Node::internal): the pseudo-element names the browsers use for them, and the fork's own
	// `::-godot-*` ones, each to the tag of the part's element.
	static bool part_by_name(const String &p_name, StringName &r_tag) {
		struct Entry {
			const char *name;
			const char *part;
		};
		static const Entry table[] = {
			{ "-webkit-slider-thumb", "slider-thumb" },
			{ "-moz-range-thumb", "slider-thumb" },
			{ "-webkit-slider-runnable-track", "slider-track" },
			{ "-moz-range-track", "slider-track" },
			{ "-moz-range-progress", "slider-progress" },
			{ "-webkit-progress-bar", "progress-bar" },
			{ "-webkit-progress-value", "progress-value" },
			{ "-moz-progress-bar", "progress-value" },
			{ "-webkit-meter-bar", "meter-bar" },
			{ "-webkit-meter-optimum-value", "meter-optimum" },
			{ "-webkit-meter-suboptimum-value", "meter-suboptimum" },
			{ "-webkit-meter-even-less-good-value", "meter-even-less-good" },
			{ "-webkit-inner-spin-button", "inner-spin-button" },
			{ "-webkit-outer-spin-button", "outer-spin-button" },
			{ "-webkit-calendar-picker-indicator", "calendar-picker-indicator" },
			{ "-webkit-search-cancel-button", "search-cancel-button" },
			{ "-webkit-color-swatch-wrapper", "color-swatch-wrapper" },
			{ "-webkit-color-swatch", "color-swatch" },
			{ "-moz-color-swatch", "color-swatch" },
			{ "file-selector-button", "file-selector-button" },
			{ "-webkit-resizer", "resizer" },
			{ "-webkit-file-upload-button", "file-selector-button" },
			{ "picker-icon", "picker-icon" },
			{ "checkmark", "checkmark" },
			{ "track", "switch-track" },
			{ "thumb", "switch-thumb" },
			// Parts of Chrome's own look that have no element here (no search decoration is drawn, a date shows its fields): a rule for them is valid, as in
			// Chrome (Tailwind's preflight and Pico write them), and matches nothing.
			{ "-webkit-search-decoration", "search-decoration" },
			// Chrome 159 still parses ::-webkit-details-marker and applies nothing from it (the disclosure triangle is the summary's ::marker): Pico, daisyUI and
			// Tailwind's `marker:` variant write `summary::-webkit-details-marker { display: none }`, which shows no change there either.
			{ "-webkit-details-marker", "details-marker" },
			{ "-webkit-date-and-time-value", "date-and-time-value" },
			{ "-webkit-datetime-edit", "datetime-edit" },
			{ "-webkit-datetime-edit-fields-wrapper", "datetime-edit-fields" },
			{ "-webkit-datetime-edit-text", "datetime-edit-text" },
			{ "-webkit-datetime-edit-year-field", "datetime-edit-year" },
			{ "-webkit-datetime-edit-month-field", "datetime-edit-month" },
			{ "-webkit-datetime-edit-day-field", "datetime-edit-day" },
			{ "-webkit-datetime-edit-hour-field", "datetime-edit-hour" },
			{ "-webkit-datetime-edit-minute-field", "datetime-edit-minute" },
			{ "-webkit-datetime-edit-second-field", "datetime-edit-second" },
			{ "-webkit-datetime-edit-ampm-field", "datetime-edit-ampm" },
			{ "-webkit-datetime-edit-meridiem-field", "datetime-edit-ampm" },
			{ "-webkit-datetime-edit-millisecond-field", "datetime-edit-millisecond" },
			{ "-webkit-datetime-edit-week-field", "datetime-edit-week" },
		};
		for (const Entry &e : table) {
			if (p_name == e.name) {
				r_tag = StringName(String("-godot-pe-") + e.part);
				return true;
			}
		}
		// Chrome's names for the parts of a video's controls that authors may style: `-webkit-media-controls`, `-webkit-media-controls-panel`
		// ... (the engine's own parts of the bar are `-godot-media-*`, below).
		if (p_name.begins_with("-webkit-media-controls") && p_name.length() > 8) {
			r_tag = StringName(String("-godot-pe-") + p_name.substr(8));
			return true;
		}
		if (p_name.begins_with("-godot-") && p_name.length() > 7) {
			r_tag = StringName(String("-godot-pe-") + p_name.substr(7));
			return true;
		}
		return false;
	}

	// p_all_names != nullptr: appends every name the table has (in table order) and returns false, for tools that list them.
	static bool pseudo_class_by_name(const String &p_name, PseudoClass &r_out, Vector<String> *p_all_names = nullptr) {
		struct Entry {
			const char *name;
			PseudoClass pseudo;
		};
		static const Entry table[] = {
			{ "root", PSEUDO_ROOT },
			{ "active-view-transition", PSEUDO_ACTIVE_VT },
			{ "empty", PSEUDO_EMPTY },
			{ "first-child", PSEUDO_FIRST_CHILD },
			{ "last-child", PSEUDO_LAST_CHILD },
			{ "only-child", PSEUDO_ONLY_CHILD },
			{ "first-of-type", PSEUDO_FIRST_OF_TYPE },
			{ "last-of-type", PSEUDO_LAST_OF_TYPE },
			{ "only-of-type", PSEUDO_ONLY_OF_TYPE },
			{ "hover", PSEUDO_HOVER },
			{ "active", PSEUDO_ACTIVE },
			{ "focus", PSEUDO_FOCUS },
			{ "focus-visible", PSEUDO_FOCUS_VISIBLE },
			{ "focus-within", PSEUDO_FOCUS_WITHIN },
			{ "checked", PSEUDO_CHECKED },
			{ "disabled", PSEUDO_DISABLED },
			{ "enabled", PSEUDO_ENABLED },
			{ "target", PSEUDO_TARGET },
			{ "link", PSEUDO_LINK },
			{ "any-link", PSEUDO_LINK },
			{ "visited", PSEUDO_VISITED },
			{ "placeholder-shown", PSEUDO_PLACEHOLDER_SHOWN },
			{ "-godot-gamepad", PSEUDO_GAMEPAD },
			{ "-godot-dragging", PSEUDO_DRAGGING },
			{ "-godot-drop-target", PSEUDO_DROP_TARGET },
			{ "-godot-drag-image", PSEUDO_DRAG_IMAGE },
			{ "-godot-inert", PSEUDO_INERT },
			{ "modal", PSEUDO_MODAL },
			{ "-godot-modal", PSEUDO_MODAL },
			{ "-godot-holding", PSEUDO_HOLDING },
			{ "scope", PSEUDO_SCOPE },
			{ "horizontal", PSEUDO_SB_HORIZONTAL },
			{ "vertical", PSEUDO_SB_VERTICAL },
			{ "start", PSEUDO_SB_START },
			{ "end", PSEUDO_SB_END },
			{ "decrement", PSEUDO_SB_DECREMENT },
			{ "increment", PSEUDO_SB_INCREMENT },
			{ "no-button", PSEUDO_SB_NO_BUTTON },
			{ "single-button", PSEUDO_SB_SINGLE_BUTTON },
			{ "double-button", PSEUDO_SB_DOUBLE_BUTTON },
			{ "corner-present", PSEUDO_SB_CORNER_PRESENT },
			{ "window-inactive", PSEUDO_SB_WINDOW_INACTIVE },
			{ "-godot-native", PSEUDO_NATIVE },
			{ "-godot-native-auto", PSEUDO_NATIVE_AUTO },
			{ "-godot-native-base", PSEUDO_NATIVE_BASE },
			{ "-godot-themed", PSEUDO_THEMED },
			{ "-godot-vertical", PSEUDO_VERTICAL },
			{ "-godot-vertical-lr", PSEUDO_VERTICAL_LR },
			{ "-godot-dark", PSEUDO_DARK },
			{ "open", PSEUDO_OPEN },
			{ "popover-open", PSEUDO_POPOVER_OPEN },
			{ "-godot-top-layer", PSEUDO_TOP_LAYER },
			{ "required", PSEUDO_REQUIRED },
			{ "optional", PSEUDO_OPTIONAL },
			{ "read-only", PSEUDO_READ_ONLY },
			{ "read-write", PSEUDO_READ_WRITE },
			{ "valid", PSEUDO_VALID },
			{ "invalid", PSEUDO_INVALID },
			{ "user-valid", PSEUDO_USER_VALID },
			{ "user-invalid", PSEUDO_USER_INVALID },
			{ "in-range", PSEUDO_IN_RANGE },
			{ "out-of-range", PSEUDO_OUT_OF_RANGE },
			{ "indeterminate", PSEUDO_INDETERMINATE },
			{ "default", PSEUDO_DEFAULT },
			{ "-godot-selected", PSEUDO_SELECTED },
			{ "-godot-today", PSEUDO_TODAY },
			{ "-godot-outside", PSEUDO_OUTSIDE },
			{ "host", PSEUDO_HOST },
			{ "autofill", PSEUDO_AUTOFILL },
			{ "-webkit-autofill", PSEUDO_AUTOFILL },
		};
		if (p_all_names) {
			for (const Entry &e : table) {
				p_all_names->push_back(e.name);
			}
			return false;
		}
		for (const Entry &e : table) {
			if (p_name == e.name) {
				r_out = e.pseudo;
				return true;
			}
		}
		return false;
	}

public:
	static Vector<String> get_pseudo_class_names() {
		Vector<String> names;
		PseudoClass unused;
		pseudo_class_by_name(String(), unused, &names);
		return names;
	}

	// The values :-godot-device() takes, in the order the documentation lists them.
	static const char *const *get_device_names() {
		static const char *const names[] = { "keyboard", "mouse", "gamepad", "touch", "xbox", "playstation", "switch", "generic", nullptr };
		return names;
	}

private:
	// Whether a selector list (a :not(), :is() or :where() argument) names nothing but user action pseudo-classes, as Chrome requires after a
	// `::-webkit-*` part: `::-webkit-slider-thumb:not(:hover)` and `:is(:hover, :active)` stand, `:not([disabled])` and `:disabled` do not.
	static bool is_user_action_list(const SelectorList *p_list) {
		if (!p_list) {
			return false;
		}
		for (const Selector &sel : p_list->selectors) {
			for (const CompoundSelector &compound : sel.compounds) {
				for (const SimpleSelector &ss : compound.simple) {
					if (ss.type != SEL_PSEUDO_CLASS) {
						return false;
					}
					switch (ss.pseudo) {
						case PSEUDO_HOVER:
						case PSEUDO_ACTIVE:
						case PSEUDO_FOCUS:
						case PSEUDO_FOCUS_VISIBLE:
						case PSEUDO_FOCUS_WITHIN:
							break;
						case PSEUDO_NOT:
						case PSEUDO_IS:
						case PSEUDO_WHERE:
							if (!is_user_action_list(ss.argument())) {
								return false;
							}
							break;
						default:
							return false;
					}
				}
			}
		}
		return true;
	}

	bool parse_pseudo(CompoundBuild &r_compound) {
		// T[i] is ':'.
		int j = i + 1;
		bool double_colon = false;
		if (j < end && T[j].type == CSS_TOKEN_COLON) {
			double_colon = true;
			j++;
		}
		if (j >= end) {
			return false;
		}
		if (double_colon && (T[j].type == CSS_TOKEN_IDENT || T[j].type == CSS_TOKEN_FUNCTION)) {
			// The pseudo-elements of a view transition are elements the view adds while it runs (view/html_view_transition.cpp), so the
			// selector is that element's tag, with the transition name in an attribute: ::view-transition-group(card) is
			// godot-vt-group[data-vt-name="card"]. `html::view-transition-group(...)` and `:root::...` are what authors write: the root
			// part goes, since these elements sit in a tree of their own.
			static const struct {
				const char *pseudo;
				const char *tag;
				bool named;
			} view_transition_pseudos[] = {
				{ "view-transition", "godot-view-transition", false },
				{ "view-transition-group", "godot-vt-group", true },
				{ "view-transition-image-pair", "godot-vt-image-pair", true },
				{ "view-transition-old", "godot-vt-old", true },
				{ "view-transition-new", "godot-vt-new", true },
			};
			const String pseudo_name = T[j].value.to_lower();
			for (const auto &vt : view_transition_pseudos) {
				if (pseudo_name != vt.pseudo) {
					continue;
				}
				const bool is_function = T[j].type == CSS_TOKEN_FUNCTION;
				if (is_function != vt.named) {
					return false;
				}
				for (const SimpleSelector &existing : r_compound.simple) {
					const bool root_part = existing.type == SEL_UNIVERSAL || (existing.type == SEL_TYPE && existing.name == "html") || (existing.type == SEL_PSEUDO_CLASS && (existing.pseudo == PSEUDO_ROOT || existing.pseudo == PSEUDO_ACTIVE_VT || existing.pseudo == PSEUDO_ACTIVE_VT_TYPE));
					if (!root_part) {
						return false;
					}
				}
				// What the originating element has to be (a transition is active, with this type) stays in the compound.
				Vector<SimpleSelector> kept;
				for (const SimpleSelector &existing : r_compound.simple) {
					if (existing.type == SEL_PSEUDO_CLASS && (existing.pseudo == PSEUDO_ACTIVE_VT || existing.pseudo == PSEUDO_ACTIVE_VT_TYPE)) {
						kept.push_back(existing);
					}
				}
				r_compound.simple.clear();
				SimpleSelector tag;
				tag.type = SEL_TYPE;
				tag.name = StringName(vt.tag);
				r_compound.simple.push_back(tag);
				for (const SimpleSelector &k : kept) {
					r_compound.simple.push_back(k);
				}
				int next = j + 1;
				if (is_function) {
					const int close = find_close(j);
					if (close < 0) {
						return false;
					}
					int k = j + 1;
					while (k < close && T[k].type == CSS_TOKEN_WHITESPACE) {
						k++;
					}
					if (k >= close || (T[k].type != CSS_TOKEN_IDENT && !is_delim(k, '*'))) {
						return false;
					}
					const String argument = T[k].type == CSS_TOKEN_IDENT ? T[k].value : String("*");
					for (int m = k + 1; m < close; m++) {
						if (T[m].type != CSS_TOKEN_WHITESPACE) {
							return false;
						}
					}
					if (argument != "*") {
						SimpleSelector attribute;
						attribute.type = SEL_ATTRIBUTE;
						attribute.name = StringName("data-vt-name");
						attribute.attr_op = ATTR_EQUALS;
						attribute.set_value(argument);
						r_compound.simple.push_back(attribute);
					}
					next = close + 1;
				}
				i = next;
				return true;
			}
		}
		SimpleSelector simple;
		if (T[j].type == CSS_TOKEN_IDENT) {
			const String name = T[j].value.to_lower();
			PseudoElement element;
			PseudoClass pseudo;
			StringName part_tag;
			if (double_colon && name == "-godot-virtual-cursor") {
				// The virtual cursor is an element the view adds (<godot-virtual-cursor>), so its pseudo-element is that tag.
				simple.type = SEL_TYPE;
				simple.name = StringName("godot-virtual-cursor");
			} else if (double_colon && !pseudo_element_by_name(name, element) && part_by_name(name, part_tag)) {
				simple.type = SEL_PSEUDO_ELEMENT;
				simple.pseudo_element = PSEUDO_ELEMENT_PART;
				simple.name = part_tag;
				user_action_only = name.begins_with("-webkit-") && name != "-webkit-resizer"; // (the resizer, like the scrollbar, takes more)
			} else if (double_colon || name == "before" || name == "after" || name == "first-line" || name == "first-letter") {
				// Single-colon ::before, ::after, ::first-line and ::first-letter are the CSS 2 spelling every browser keeps.
				if (!pseudo_element_by_name(name, element)) {
					return false;
				}
				simple.type = SEL_PSEUDO_ELEMENT;
				simple.pseudo_element = element;
			} else if (name == "current" && !r_compound.simple.is_empty() && r_compound.simple[r_compound.simple.size() - 1].type == SEL_PSEUDO_ELEMENT && r_compound.simple[r_compound.simple.size() - 1].pseudo_element == PSEUDO_ELEMENT_SEARCH_TEXT) {
				// ::search-text:current is the one match find in page is on (Highlight Pseudo-elements 4).
				r_compound.simple[r_compound.simple.size() - 1].pseudo_element = PSEUDO_ELEMENT_SEARCH_TEXT_CURRENT;
				i = j + 1;
				return true;
			} else if (pseudo_class_by_name(name, pseudo)) {
				simple.type = SEL_PSEUDO_CLASS;
				simple.pseudo = pseudo;
				if (user_action_only && pseudo != PSEUDO_HOVER && pseudo != PSEUDO_ACTIVE && pseudo != PSEUDO_FOCUS && pseudo != PSEUDO_FOCUS_VISIBLE && pseudo != PSEUDO_FOCUS_WITHIN) {
					return false; // Chrome drops the rule
				}
			} else {
				return false;
			}
			i = j + 1;
			r_compound.simple.push_back(simple);
			return true;
		}
		if (T[j].type != CSS_TOKEN_FUNCTION) {
			return false;
		}
		const String name = T[j].value.to_lower();
		const int close = find_close(j);
		if (close < 0) {
			return false;
		}
		if (double_colon) {
			// ::picker(select)
			if (name != "picker") {
				return false;
			}
			bool select = false;
			for (int k = j + 1; k < close; k++) {
				if (T[k].type == CSS_TOKEN_IDENT && T[k].value.to_lower() == "select") {
					select = true;
				} else if (T[k].type != CSS_TOKEN_WHITESPACE) {
					return false;
				}
			}
			if (!select) {
				return false;
			}
			simple.type = SEL_PSEUDO_ELEMENT;
			simple.pseudo_element = PSEUDO_ELEMENT_PART;
			simple.name = StringName("-godot-pe-picker");
			i = close + 1;
			r_compound.simple.push_back(simple);
			return true;
		}
		simple.type = SEL_PSEUDO_CLASS;
		if (user_action_only && name != "not" && name != "is" && name != "where" && name != "matches" && name != "-webkit-any" && name != "-moz-any") {
			return false; // :has(), :nth-child(), :lang() and the rest are not user action pseudo-classes
		}
		if (name == "not" || name == "is" || name == "where" || name == "matches" || name == "-webkit-any" || name == "-moz-any") {
			simple.pseudo = name == "not" ? PSEUDO_NOT : (name == "where" ? PSEUDO_WHERE : PSEUDO_IS);
			if (!parse_selector_argument(j + 1, close, name != "not", simple)) {
				return false;
			}
			if (user_action_only && !is_user_action_list(simple.argument())) {
				return false;
			}
		} else if (name == "host") {
			// `:host(<compound>)`: valid anywhere, as in Chrome (Tailwind 4 and Pico write `:root, :host`), and it matches nothing outside a shadow tree.
			simple.pseudo = PSEUDO_HOST;
			if (!parse_selector_argument(j + 1, close, false, simple)) {
				return false;
			}
		} else if (name == "has") {
			simple.pseudo = PSEUDO_HAS;
			if (!parse_has_argument(j + 1, close, simple)) {
				return false;
			}
		} else if (name == "nth-child" || name == "nth-last-child" || name == "nth-of-type" || name == "nth-last-of-type") {
			simple.pseudo = name == "nth-child" ? PSEUDO_NTH_CHILD : (name == "nth-last-child" ? PSEUDO_NTH_LAST_CHILD : (name == "nth-of-type" ? PSEUDO_NTH_OF_TYPE : PSEUDO_NTH_LAST_OF_TYPE));
			int anb_end = close;
			int of_selectors = -1;
			if (simple.pseudo == PSEUDO_NTH_CHILD || simple.pseudo == PSEUDO_NTH_LAST_CHILD) {
				for (int k = j + 1; k < close; k++) {
					if (T[k].type == CSS_TOKEN_IDENT && T[k].value.to_lower() == "of") {
						anb_end = k;
						of_selectors = k + 1;
						break;
					}
				}
			}
			int32_t nth_a = 0;
			int32_t nth_b = 0;
			if (!parse_anb(j + 1, anb_end, nth_a, nth_b)) {
				return false;
			}
			if (of_selectors >= 0 && !parse_selector_argument(of_selectors, close, false, simple)) {
				return false;
			}
			simple.set_nth(nth_a, nth_b); // after the list: it is the same holder
		} else if (name == "lang") {
			simple.pseudo = PSEUDO_LANG;
			String languages;
			for (int k = j + 1; k < close; k++) {
				if (T[k].type == CSS_TOKEN_IDENT || T[k].type == CSS_TOKEN_STRING) {
					if (!languages.is_empty()) {
						languages += ",";
					}
					languages += T[k].value;
				} else if (T[k].type != CSS_TOKEN_COMMA && T[k].type != CSS_TOKEN_WHITESPACE) {
					return false;
				}
			}
			if (languages.is_empty()) {
				return false;
			}
			simple.set_value(languages);
		} else if (name == "-godot-device") {
			simple.pseudo = PSEUDO_DEVICE;
			int k = j + 1;
			while (k < close && T[k].type == CSS_TOKEN_WHITESPACE) {
				k++;
			}
			if (k >= close || T[k].type != CSS_TOKEN_IDENT) {
				return false;
			}
			simple.set_value(T[k].value.to_lower());
			bool known_device = false;
			for (const char *const *d = get_device_names(); *d; d++) {
				known_device = known_device || simple.value() == *d;
			}
			if (!known_device) {
				return false;
			}
		} else if (name == "active-view-transition-type") {
			simple.pseudo = PSEUDO_ACTIVE_VT_TYPE;
			String types;
			for (int k = j + 1; k < close; k++) {
				if (T[k].type == CSS_TOKEN_IDENT) {
					types += (types.is_empty() ? "" : ",") + T[k].value; // types are case sensitive
				} else if (T[k].type != CSS_TOKEN_COMMA && T[k].type != CSS_TOKEN_WHITESPACE) {
					return false;
				}
			}
			if (types.is_empty()) {
				return false;
			}
			simple.set_value(types);
		} else if (name == "dir") {
			simple.pseudo = PSEUDO_DIR;
			int k = j + 1;
			while (k < close && T[k].type == CSS_TOKEN_WHITESPACE) {
				k++;
			}
			if (k >= close || T[k].type != CSS_TOKEN_IDENT) {
				return false;
			}
			const String direction = T[k].value.to_lower();
			if (direction != "ltr" && direction != "rtl") {
				return false;
			}
			simple.set_value(direction);
		} else {
			return false;
		}
		i = close + 1;
		r_compound.simple.push_back(simple);
		return true;
	}

	bool parse_compound(CompoundBuild &r_compound) {
		bool any = false;
		user_action_only = false;
		if (!at_end()) {
			if (T[i].type == CSS_TOKEN_IDENT) {
				SimpleSelector simple;
				simple.type = SEL_TYPE;
				simple.name = StringName(T[i].value.to_lower());
				r_compound.simple.push_back(simple);
				i++;
				any = true;
			} else if (is_delim(i, '*')) {
				SimpleSelector simple;
				simple.type = SEL_UNIVERSAL;
				r_compound.simple.push_back(simple);
				i++;
				any = true;
			}
			if (any && is_delim(i, '|')) {
				return false; // Namespaces are not supported.
			}
		}
		while (!at_end()) {
			const CssToken &t = T[i];
			if (t.type == CSS_TOKEN_HASH) {
				if (!t.hash_is_id) {
					return false;
				}
				SimpleSelector simple;
				simple.type = SEL_ID;
				simple.name = StringName(t.value);
				r_compound.simple.push_back(simple);
				i++;
			} else if (t.type == CSS_TOKEN_DELIM && t.value == ".") {
				if (i + 1 >= end || T[i + 1].type != CSS_TOKEN_IDENT) {
					return false;
				}
				SimpleSelector simple;
				simple.type = SEL_CLASS;
				simple.name = StringName(T[i + 1].value);
				r_compound.simple.push_back(simple);
				i += 2;
			} else if (t.type == CSS_TOKEN_DELIM && t.value == "&") {
				r_compound.simple.push_back(make_nesting_simple());
				i++;
			} else if (t.type == CSS_TOKEN_OPEN_SQUARE) {
				if (!parse_attribute(r_compound)) {
					return false;
				}
			} else if (t.type == CSS_TOKEN_COLON) {
				if (!parse_pseudo(r_compound)) {
					return false;
				}
			} else {
				break;
			}
			any = true;
		}
		return any;
	}

	void finish_selector(Selector &r_selector) {
		// Pseudo-element of the subject.
		r_selector.pseudo_element = PSEUDO_ELEMENT_NONE;
		const CompoundSelector &subject = r_selector.compounds.back();
		for (const SimpleSelector &s : subject.simple) {
			if (s.type == SEL_PSEUDO_ELEMENT) {
				r_selector.pseudo_element = s.pseudo_element;
			}
		}

		// Specificity, Selectors 4 section 17.
		uint32_t a = 0, b = 0, c = 0;
		for (const CompoundSelector &compound : r_selector.compounds) {
			for (const SimpleSelector &s : compound.simple) {
				switch (s.type) {
					case SEL_ID:
						a++;
						break;
					case SEL_CLASS:
					case SEL_ATTRIBUTE:
						b++;
						break;
					case SEL_TYPE:
					case SEL_PSEUDO_ELEMENT:
						c++;
						break;
					case SEL_PSEUDO_CLASS: {
						uint32_t arg = 0;
						switch (s.pseudo) {
							case PSEUDO_WHERE:
								break; // Zero.
							case PSEUDO_IS:
							case PSEUDO_NOT:
							case PSEUDO_HAS:
								arg = _max_specificity(s.argument());
								a += arg >> 20;
								b += (arg >> 10) & 1023;
								c += arg & 1023;
								break;
							default:
								b++;
								if (_is_nth_pseudo(s.pseudo) && s.argument()) {
									arg = _max_specificity(s.argument());
									a += arg >> 20;
									b += (arg >> 10) & 1023;
									c += arg & 1023;
								}
								break;
						}
					} break;
					case SEL_UNIVERSAL:
						break;
				}
			}
		}
		r_selector.specificity = _pack_specificity(a, b, c);
	}

	bool parse_complex(Selector &r_selector) {
		const int nesting_before = nesting_count;
		skip_ws();
		Combinator leading = COMBINATOR_NONE;
		if ((relative || (parent && !in_argument)) && !at_end()) {
			if (is_delim(i, '>')) {
				leading = COMBINATOR_CHILD;
			} else if (is_delim(i, '+')) {
				leading = COMBINATOR_NEXT_SIBLING;
			} else if (is_delim(i, '~')) {
				leading = COMBINATOR_SUBSEQUENT_SIBLING;
			}
			if (leading != COMBINATOR_NONE) {
				i++;
				skip_ws();
			}
		}

		// The compounds are built on a stack this thread keeps (see BuildPool).
		BuildPool &pool = _build_pool();
		const uint32_t base = pool.used;
		struct Unwind {
			BuildPool &pool;
			uint32_t base;
			~Unwind() { pool.release_to(base); }
		} unwind{ pool, base };
		Combinator pending = COMBINATOR_NONE;
		while (true) {
			CompoundBuild *compound = pool.acquire();
			if (!parse_compound(*compound)) {
				return false;
			}
			compound->combinator = pending;
			// `host::part:state` is the host compound, then a descendant compound for the part's element.
			int part_at = -1;
			for (int k = 0; k < (int)compound->simple.size(); k++) {
				if (compound->simple[k].type == SEL_PSEUDO_ELEMENT && compound->simple[k].pseudo_element == PSEUDO_ELEMENT_PART) {
					part_at = k;
					break;
				}
			}
			if (part_at >= 0) {
				CompoundBuild *part = pool.acquire();
				part->combinator = COMBINATOR_DESCENDANT;
				SimpleSelector type;
				type.type = SEL_TYPE;
				type.name = compound->simple[part_at].name;
				part->simple.push_back(type);
				for (int k = part_at + 1; k < (int)compound->simple.size(); k++) {
					part->simple.push_back(compound->simple[k]);
				}
				compound->simple.resize(part_at); // the host: what came before the ::part
				if (compound->simple.is_empty()) {
					SimpleSelector any;
					any.type = SEL_UNIVERSAL;
					compound->simple.push_back(any);
				}
			}

			bool had_space = false;
			while (!at_end() && T[i].type == CSS_TOKEN_WHITESPACE) {
				i++;
				had_space = true;
			}
			if (at_end() || T[i].type == CSS_TOKEN_COMMA) {
				break;
			}
			if (is_delim(i, '>') || is_delim(i, '+') || is_delim(i, '~')) {
				pending = is_delim(i, '>') ? COMBINATOR_CHILD : (is_delim(i, '+') ? COMBINATOR_NEXT_SIBLING : COMBINATOR_SUBSEQUENT_SIBLING);
				i++;
				skip_ws();
				if (at_end() || T[i].type == CSS_TOKEN_COMMA) {
					return false;
				}
			} else if (had_space) {
				pending = COMBINATOR_DESCENDANT;
			} else {
				return false;
			}
		}

		if (relative) {
			// A :has() argument: the first compound relates to the anchor through the leading combinator (descendant by default).
			pool.items[base]->combinator = leading != COMBINATOR_NONE ? leading : COMBINATOR_DESCENDANT;
		} else if (parent && !in_argument) {
			bool saw_nesting = nesting_count > nesting_before;
			if (!saw_nesting && parent->scope_root) {
				// In @scope a selector that names :scope already says where it starts.
				for (uint32_t k = base; k < pool.used; k++) {
					for (const SimpleSelector &ss : pool.items[k]->simple) {
						saw_nesting = saw_nesting || (ss.type == SEL_PSEUDO_CLASS && ss.pseudo == PSEUDO_SCOPE);
					}
				}
			}
			if (!saw_nesting) {
				// A relative selector: "& " (or "& >" ...) in front.
				pool.items[base]->combinator = leading != COMBINATOR_NONE ? leading : COMBINATOR_DESCENDANT;
				CompoundBuild *prefix = pool.acquire();
				prefix->simple.push_back(make_nesting_simple());
				for (uint32_t k = pool.used - 1; k > base; k--) {
					pool.items[k] = pool.items[k - 1];
				}
				pool.items[base] = prefix;
			} else if (leading != COMBINATOR_NONE) {
				return false;
			}
		} else if (leading != COMBINATOR_NONE) {
			return false;
		}
		// One flat array from here on, one block sized for all of it; a compound that could not be numbered (more than 32,767 simple selectors) is
		// an invalid selector.
		int total = 0;
		for (uint32_t k = base; k < pool.used; k++) {
			total += pool.items[k]->simple.size();
		}
		r_selector.compounds.clear();
		r_selector.compounds.reserve_parts(total);
		for (uint32_t k = base; k < pool.used; k++) {
			if (!r_selector.compounds.take(*pool.items[k])) {
				r_selector.compounds.clear();
				return false;
			}
		}
		finish_selector(r_selector);
		return true;
	}

public:
	SelectorParser(const CssToken *p_tokens, int p_begin, int p_end, const SelectorList *p_parent) :
			T(p_tokens), i(p_begin), end(p_end), parent(p_parent) {}

	// A comma separated list over [begin, end). Forgiving lists (:is(), :where()) drop what does not parse.
	bool parse_list(SelectorList &r_list, bool p_forgiving) {
		while (true) {
			skip_ws();
			if (at_end()) {
				// An empty list, or a comma with nothing after it.
				if (p_forgiving) {
					break;
				}
				return false;
			}
			const int start = i;
			Selector selector;
			const bool ok = parse_complex(selector);
			if (ok && (at_end() || T[i].type == CSS_TOKEN_COMMA)) {
				r_list.selectors.push_back(selector);
			} else if (!p_forgiving) {
				return false;
			} else {
				i = next_top_level_comma(start);
			}
			if (!at_end() && T[i].type == CSS_TOKEN_COMMA) {
				i++;
				continue;
			}
			break;
		}
		return p_forgiving || !r_list.selectors.is_empty();
	}
};

// ---- Matching ----

static _FORCE_INLINE_ NodeId _prev_element(const Dom &p_dom, NodeId p_node) {
	NodeId n = p_dom.get(p_node).prev_sibling;
	while (n != INVALID_NODE && (p_dom.get(n).type != NODE_ELEMENT || p_dom.get(n).internal)) {
		n = p_dom.get(n).prev_sibling;
	}
	return n;
}

static _FORCE_INLINE_ NodeId _next_element(const Dom &p_dom, NodeId p_node) {
	NodeId n = p_dom.get(p_node).next_sibling;
	while (n != INVALID_NODE && (p_dom.get(n).type != NODE_ELEMENT || p_dom.get(n).internal)) {
		n = p_dom.get(n).next_sibling;
	}
	return n;
}

static bool _anb_matches(int32_t p_a, int32_t p_b, int32_t p_position) {
	if (p_a == 0) {
		return p_position == p_b;
	}
	// 64 bits: a and b reach +-INT32_MAX, and position - b or INT32_MIN / -1 would trap in 32.
	const int64_t diff = (int64_t)p_position - p_b;
	return diff % p_a == 0 && diff / p_a >= 0;
}

static bool _is_form_control(const StringName &p_tag) {
	return p_tag == "button" || p_tag == "input" || p_tag == "select" || p_tag == "textarea" || p_tag == "optgroup" || p_tag == "option" || p_tag == "fieldset";
}

static bool _matches_selector(const Selector &p_selector, int p_start, const Dom &p_dom, NodeId p_element, NodeId p_scope);

static String _input_type(const Dom &p_dom, NodeId p_element) {
	const String *t = p_dom.get_attribute(p_element, SEL_ATTR("type"));
	return t ? t->to_lower() : String("text");
}

// Controls the constraint validation applies to (HTML 4.10.15.2): not disabled, not hidden, not a button.
static bool _is_validation_candidate(const Dom &p_dom, NodeId p_element) {
	const Node &node = p_dom.get(p_element);
	if (node.tag == "form") {
		return true;
	}
	if (node.tag != "input" && node.tag != "select" && node.tag != "textarea") {
		return false;
	}
	if ((node.state & STATE_DISABLED) || p_dom.has_attribute(p_element, SEL_ATTR("disabled"))) {
		return false;
	}
	if (node.tag == "input") {
		const String t = _input_type(p_dom, p_element);
		if (t == "hidden" || t == "button" || t == "submit" || t == "reset" || t == "image") {
			return false;
		}
		if (p_dom.has_attribute(p_element, SEL_ATTR("readonly")) && t != "checkbox" && t != "radio") {
			return false;
		}
	} else if (node.tag == "textarea" && p_dom.has_attribute(p_element, SEL_ATTR("readonly"))) {
		return false;
	}
	return true;
}

// ---- Directionality (HTML "the directionality of an element"; :dir() and the UA's [dir] rules read it) ----

// A strong right-to-left character (bidi class R or AL): the Hebrew, Arabic, Syriac, Thaana, NKo and Samaritan blocks,
// their presentation forms and the right-to-left planes, letters only (Arabic-Indic digits are not strong), plus RLM.
static bool _is_strong_rtl(char32_t p_c) {
	if (p_c == 0x200F) {
		return true;
	}
	const bool in_block = (p_c >= 0x0590 && p_c <= 0x08FF) || (p_c >= 0xFB1D && p_c <= 0xFDFF) || (p_c >= 0xFE70 && p_c <= 0xFEFF) || (p_c >= 0x10800 && p_c <= 0x10FFF) || (p_c >= 0x1E800 && p_c <= 0x1EFFF);
	if (!in_block) {
		return false;
	}
	if ((p_c >= 0x0660 && p_c <= 0x0669) || (p_c >= 0x06F0 && p_c <= 0x06F9) || (p_c >= 0x0600 && p_c <= 0x0605) || (p_c >= 0x0591 && p_c <= 0x05BD)) {
		return false; // digits, number signs and combining points
	}
	return true;
}

static bool _has_range_limits(const Dom &p_dom, NodeId p_element) {
	const Node &node = p_dom.get(p_element);
	if (node.tag != "input") {
		return false;
	}
	const String t = _input_type(p_dom, p_element);
	if (t != "number" && t != "range" && t != "date" && t != "time" && t != "datetime-local" && t != "month" && t != "week") {
		return false;
	}
	return p_dom.has_attribute(p_element, SEL_ATTR("min")) || p_dom.has_attribute(p_element, SEL_ATTR("max"));
}

static bool _is_read_write(const Dom &p_dom, NodeId p_element) {
	const Node &node = p_dom.get(p_element);
	if (node.tag == "textarea") {
		return !p_dom.has_attribute(p_element, SEL_ATTR("readonly")) && !p_dom.has_attribute(p_element, SEL_ATTR("disabled"));
	}
	if (node.tag == "input") {
		const String t = _input_type(p_dom, p_element);
		static const char *const writable[] = { "text", "search", "url", "tel", "email", "password", "date", "datetime-local", "month", "week", "time", "number" };
		for (const char *w : writable) {
			if (t == w) {
				return !p_dom.has_attribute(p_element, SEL_ATTR("readonly")) && !p_dom.has_attribute(p_element, SEL_ATTR("disabled"));
			}
		}
		return false;
	}
	const String *ce = p_dom.get_attribute(p_element, SEL_ATTR("contenteditable"));
	return ce && (ce->is_empty() || ce->to_lower() == "true");
}

// 1 when the first strong character in p_text is right-to-left, 0 when left-to-right, -1 when there is none.
static int _first_strong(const String &p_text) {
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (_is_strong_rtl(c)) {
			return 1;
		}
		if (c == 0x200E || is_unicode_identifier_start(c)) {
			return 0;
		}
	}
	return -1;
}

// The "auto" direction of p_element: its text (and its text-like descendants') first strong character, skipping what has
// a direction of its own or is not content (<bdi>, <script>, <style>, <textarea>, an element with dir=ltr|rtl|auto).
// -1 when it has none.
static int _auto_direction(const Dom &p_dom, NodeId p_element) {
	static const AttrName dir_name("dir"), value_name("value");
	static const StringName bdi_tag("bdi"), script_tag("script"), style_tag("style"), textarea_tag("textarea"), input_tag("input");
	if (p_dom.get(p_element).tag == input_tag) {
		const String *value = p_dom.get_attribute(p_element, value_name);
		return value ? _first_strong(*value) : -1;
	}
	NodeId n = p_dom.next_in_tree_order(p_element, p_element);
	while (n != INVALID_NODE) {
		const HtmlUI::Node &node = p_dom.get(n);
		if (node.type == NODE_TEXT) {
			const int d = _first_strong(node.text);
			if (d >= 0) {
				return d;
			}
		} else if (node.type == NODE_ELEMENT) {
			bool skip = node.tag == bdi_tag || node.tag == script_tag || node.tag == style_tag || node.tag == textarea_tag;
			if (!skip) {
				if (const String *dir = p_dom.get_attribute(n, dir_name)) {
					const String d = dir->strip_edges().to_lower();
					skip = d == "ltr" || d == "rtl" || d == "auto";
				}
			}
			if (skip) {
				// Continue after this subtree.
				NodeId next = node.next_sibling;
				NodeId up = n;
				while (next == INVALID_NODE && up != p_element) {
					up = p_dom.get(up).parent;
					if (up == p_element || up == INVALID_NODE) {
						return -1;
					}
					next = p_dom.get(up).next_sibling;
				}
				n = next;
				continue;
			}
		}
		n = p_dom.next_in_tree_order(n, p_element);
	}
	return -1;
}

static bool _resolved_direction_is_rtl(const Dom &p_dom, NodeId p_element) {
	static const AttrName dir_name("dir");
	static const StringName bdi_tag("bdi");
	for (NodeId n = p_element; n != INVALID_NODE; n = p_dom.get(n).parent) {
		if (p_dom.get(n).type != NODE_ELEMENT) {
			continue;
		}
		String d;
		if (const String *dir = p_dom.get_attribute(n, dir_name)) {
			d = dir->strip_edges().to_lower();
		}
		if (d == "ltr") {
			return false;
		}
		if (d == "rtl") {
			return true;
		}
		if (d == "auto" || (p_dom.get(n).tag == bdi_tag)) {
			// Nothing strong in an auto element: left-to-right (an <input>/<textarea> too).
			return _auto_direction(p_dom, n) == 1;
		}
	}
	return false;
}

// Counts the sibling combinators (+ and ~) that matching had to walk: the style engine's sibling style sharing reads it
// around a cascade to tell whether the result depended on the element's previous siblings.
static thread_local uint32_t g_sibling_combinator_steps = 0;

static thread_local uint32_t g_has_evaluations = 0;

// The step budget of one match (see _matches_selector()): :has() walks descendants and siblings, so it spends it too.
static constexpr uint32_t MAX_MATCH_STEPS = 50000;
static thread_local uint32_t g_match_steps = 0;
static thread_local uint32_t g_budget_exhaustions = 0;
static thread_local bool g_budget_exhausted = false; // the match in progress ran out of steps: its answer is not known
static thread_local uint32_t g_match_depth = 0;
static thread_local uint32_t g_has_depth = 0; // inside the relative selectors of a :has(), whose compounds are not subject to the :hover and :active quirk

static bool _match_compound(const CompoundSelector &p_compound, const Dom &p_dom, NodeId p_element, NodeId p_scope);

// ---- What a pass keeps about :has(~ ...) (see CssSelectorPass) ----

// For a compound reached through the `~` combinator: the last sibling of a parent that is the compound and has the rest of the
// relative selector after it, found once by a walk from the end of the list. An anchor has such a sibling after it when that one is
// after the anchor, so n anchors cost one walk and n comparisons, not n walks.
struct HasSiblingKey {
	const SimpleSelector *compound = nullptr; // the first simple selector of the compound (the compound itself is a value)
	NodeId parent = INVALID_NODE;
	NodeId scope = INVALID_NODE;
	uint32_t hash() const { return hash_murmur3_one_32((uint32_t)(((uintptr_t)compound) >> 3), hash_murmur3_one_32(parent, hash_murmur3_one_32(scope))); }
	bool operator==(const HasSiblingKey &p_other) const { return compound == p_other.compound && parent == p_other.parent && scope == p_other.scope; }
};
static thread_local const Dom *g_pass_dom = nullptr;
static thread_local uint32_t g_pass_depth = 0;
static thread_local uint64_t g_pass_version = 0;
static thread_local HashMap<HasSiblingKey, NodeId> g_pass_last_match;
static bool g_pass_enabled = true;

// For a compound of a relative selector reached through the descendant combinator: whether some descendant of an element is the compound
// (with the rest of the relative selector after it). A walk of an anchor's subtree that found nothing knows it is no of every element it
// went through, and one that found a match knows it is yes of the elements between the match and the anchor, so the anchors inside that
// one (nested menus, a tree of folders) take what the first walk saw, and do not walk it again.
struct HasSubtreeKey {
	const SimpleSelector *compound = nullptr; // the first simple selector of the compound (the compound itself is a value)
	NodeId node = INVALID_NODE;
	NodeId scope = INVALID_NODE;
	uint32_t hash() const { return hash_murmur3_one_32((uint32_t)(((uintptr_t)compound) >> 3), hash_murmur3_one_32(node, hash_murmur3_one_32(scope))); }
	bool operator==(const HasSubtreeKey &p_other) const { return compound == p_other.compound && node == p_other.node && scope == p_other.scope; }
};
static thread_local HashMap<HasSubtreeKey, bool> g_pass_subtree_has;
static thread_local uint64_t g_has_candidate_steps = 0;

// `:nth-child(n of S)`: the places of the children of a parent that are S, found once by a walk of the list. An element's place is a
// lookup in it, where it used to count the previous siblings that are S for every element (a long list was a square).
struct NthOfKey {
	const SimpleSelector *simple = nullptr;
	NodeId parent = INVALID_NODE;
	NodeId scope = INVALID_NODE;
	uint32_t hash() const { return hash_murmur3_one_32((uint32_t)(((uintptr_t)simple) >> 3), hash_murmur3_one_32(parent, hash_murmur3_one_32(scope))); }
	bool operator==(const NthOfKey &p_other) const { return simple == p_other.simple && parent == p_other.parent && scope == p_other.scope; }
};
struct NthOfPlaces {
	HashMap<NodeId, int32_t> start; // 1-based among the children that are S
	int32_t total = 0;
};
static thread_local HashMap<NthOfKey, NthOfPlaces> g_pass_nth_of;

// Whether the pass of the Dom p_dom is on, and the document is as it was when what the pass kept was made.
static bool _pass_active(const Dom &p_dom) {
	if (!g_pass_enabled || g_pass_dom != &p_dom) {
		return false;
	}
	if (g_pass_version != p_dom.get_version()) {
		g_pass_version = p_dom.get_version(); // the document changed during the pass: what was kept is not to be trusted
		g_pass_last_match.clear();
		g_pass_subtree_has.clear();
		g_pass_nth_of.clear();
	}
	return true;
}

// The end of an outermost match: when it ran out of steps its answer is not known, so it is not a match, and neither is the negation
// of what could not be settled (`:not(:has(.x))` was true for an anchor whose :has() was cut short). Said once in the console.
static bool _finish_match(bool p_result) {
	if (!g_budget_exhausted) {
		return p_result;
	}
	g_budget_exhausted = false;
	g_budget_exhaustions++;
	WARN_PRINT_ONCE(vformat("HtmlView: a selector took more than %d steps to match (a :has() over a very large subtree, or a long chain of descendant selectors) and is treated as not matching. Put a class on the elements where the data is known and select on that.", (int)MAX_MATCH_STEPS));
	return false;
}

// Whether the compound of the relative selector that starts at simple selector p_start matches below or beside p_base (through its combinator) and the rest of the
// selector matches from there on (:has() looks forward from the anchor, the reverse of every other selector).
static bool _has_match_from(const Selector &p_selector, int p_start, const Dom &p_dom, NodeId p_base, NodeId p_scope) {
	if (++g_match_steps > MAX_MATCH_STEPS) {
		g_budget_exhausted = true;
		return false;
	}
	const CompoundSelector compound = p_selector.compounds.at_start(p_start);
	const int next_start = p_selector.compounds.next_start(p_start);
	const bool last = next_start == p_selector.compounds.parts.size();
	auto candidate = [&](NodeId p_node) {
		g_has_candidate_steps++;
		if (++g_match_steps > MAX_MATCH_STEPS) {
			g_budget_exhausted = true;
			return false; // a walk below an anchor with thousands of descendants
		}
		return _match_compound(compound, p_dom, p_node, p_scope) && (last || _has_match_from(p_selector, next_start, p_dom, p_node, p_scope));
	};
	switch (compound.combinator) {
		case COMBINATOR_CHILD:
			for (NodeId c = p_dom.get(p_base).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
				if (p_dom.get(c).type == NODE_ELEMENT && candidate(c)) {
					return true;
				}
			}
			return false;
		case COMBINATOR_NEXT_SIBLING: {
			g_sibling_combinator_steps++;
			const NodeId next = _next_element(p_dom, p_base);
			return next != INVALID_NODE && candidate(next);
		}
		case COMBINATOR_SUBSEQUENT_SIBLING: {
			g_sibling_combinator_steps++;
			const NodeId parent = p_dom.get(p_base).parent;
			if (parent != INVALID_NODE && !p_dom.get(p_base).internal && _pass_active(p_dom)) {
				HasSiblingKey key;
				key.compound = compound.simple.data;
				key.parent = parent;
				key.scope = p_scope;
				NodeId found = INVALID_NODE;
				HashMap<HasSiblingKey, NodeId>::Iterator it = g_pass_last_match.find(key);
				if (it) {
					found = it->value;
				} else {
					// From the end of the list: the first one that is the compound (and has the rest after it) is the last of them.
					for (NodeId s = p_dom.get(parent).last_child; s != INVALID_NODE; s = p_dom.get(s).prev_sibling) {
						const Node &sn = p_dom.get(s);
						if (sn.type != NODE_ELEMENT || sn.internal) {
							continue;
						}
						p_dom.note_sibling_scan(1);
						if (candidate(s)) {
							found = s;
							break;
						}
					}
					if (!g_budget_exhausted) {
						g_pass_last_match.insert(key, found); // (not when the walk was cut short: that answer is not known)
					}
				}
				if (found == INVALID_NODE) {
					return false;
				}
				int32_t base_start = 0, base_end = 0, last_start = 0, last_end = 0;
				p_dom.get_element_sibling_position(p_base, base_start, base_end);
				p_dom.get_element_sibling_position(found, last_start, last_end);
				return last_start > base_start;
			}
			for (NodeId s = _next_element(p_dom, p_base); s != INVALID_NODE; s = _next_element(p_dom, s)) {
				p_dom.note_sibling_scan(1);
				if (candidate(s)) {
					return true;
				}
			}
			return false;
		}
		default: {
			if (!_pass_active(p_dom)) {
				for (NodeId n = p_dom.next_in_tree_order(p_base, p_base); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, p_base)) {
					if (p_dom.get(n).type == NODE_ELEMENT && candidate(n)) {
						return true;
					}
				}
				return false;
			}
			// What an earlier walk of this pass found out is taken, and what this one finds out is kept (see HasSubtreeKey).
			HasSubtreeKey key;
			key.compound = compound.simple.data;
			key.scope = p_scope;
			key.node = p_base;
			if (const bool *known = g_pass_subtree_has.getptr(key)) {
				return *known;
			}
			LocalVector<NodeId> seen;
			for (NodeId n = p_dom.next_in_tree_order(p_base, p_base); n != INVALID_NODE;) {
				if (p_dom.get(n).type != NODE_ELEMENT) {
					n = p_dom.next_in_tree_order(n, p_base);
					continue;
				}
				if (candidate(n)) {
					// The elements between the match and the anchor have a match below them.
					for (NodeId up = p_dom.get(n).parent; up != INVALID_NODE; up = p_dom.get(up).parent) {
						g_pass_subtree_has.insert(HasSubtreeKey{ compound.simple.data, up, p_scope }, true);
						if (up == p_base) {
							break;
						}
					}
					return true;
				}
				if (g_budget_exhausted) {
					return false;
				}
				key.node = n;
				if (const bool *below = g_pass_subtree_has.getptr(key)) {
					if (*below) {
						g_pass_subtree_has.insert(HasSubtreeKey{ compound.simple.data, p_base, p_scope }, true); // (something below it is the compound, as an earlier walk found: so is something below the anchor)
						return true;
					}
					n = p_dom.next_skipping_children(n, p_base); // (nothing below it, as an earlier walk found)
					continue;
				}
				seen.push_back(n);
				n = p_dom.next_in_tree_order(n, p_base);
			}
			if (seen.size() >= 4) {
				key.node = p_base;
				g_pass_subtree_has.insert(key, false);
				for (NodeId n : seen) {
					key.node = n;
					g_pass_subtree_has.insert(key, false);
				}
			}
			return false;
		}
	}
}

static bool _match_pseudo_class(const SimpleSelector &p_simple, const Dom &p_dom, NodeId p_element, NodeId p_scope) {
	const Node &node = p_dom.get(p_element);
	switch (p_simple.pseudo) {
		case PSEUDO_NONE:
			return false;
		case PSEUDO_ROOT:
			return node.parent == 0;
		case PSEUDO_SCOPE:
			return p_scope != INVALID_NODE ? p_element == p_scope : node.parent == 0;
		case PSEUDO_EMPTY: {
			for (NodeId c = node.first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
				const Node &child = p_dom.get(c);
				if (child.internal) {
					break;
				}
				if (child.type == NODE_ELEMENT || (child.type == NODE_TEXT && !child.text.is_empty())) {
					return false;
				}
			}
			return true;
		}
		case PSEUDO_FIRST_CHILD:
			return _prev_element(p_dom, p_element) == INVALID_NODE;
		case PSEUDO_LAST_CHILD:
			return _next_element(p_dom, p_element) == INVALID_NODE;
		case PSEUDO_ONLY_CHILD:
			return _prev_element(p_dom, p_element) == INVALID_NODE && _next_element(p_dom, p_element) == INVALID_NODE;
		case PSEUDO_FIRST_OF_TYPE:
		case PSEUDO_LAST_OF_TYPE:
		case PSEUDO_ONLY_OF_TYPE: {
			const bool before = p_simple.pseudo != PSEUDO_LAST_OF_TYPE;
			const bool after = p_simple.pseudo != PSEUDO_FIRST_OF_TYPE;
			// The place among the siblings of the type, from the cache the Dom keeps for the pass (a walk per element is quadratic on a long list).
			int32_t type_start = 0, type_end = 0;
			if (p_dom.get_element_type_position(p_element, type_start, type_end)) {
				return (!before || type_start == 1) && (!after || type_end == 1);
			}
			if (before) {
				for (NodeId n = _prev_element(p_dom, p_element); n != INVALID_NODE; n = _prev_element(p_dom, n)) {
					p_dom.note_sibling_scan(1);
					if (p_dom.get(n).tag == node.tag) {
						return false;
					}
				}
			}
			if (after) {
				for (NodeId n = _next_element(p_dom, p_element); n != INVALID_NODE; n = _next_element(p_dom, n)) {
					p_dom.note_sibling_scan(1);
					if (p_dom.get(n).tag == node.tag) {
						return false;
					}
				}
			}
			return true;
		}
		case PSEUDO_NTH_CHILD:
		case PSEUDO_NTH_LAST_CHILD:
		case PSEUDO_NTH_OF_TYPE:
		case PSEUDO_NTH_LAST_OF_TYPE: {
			if (!p_simple.argument() && node.type == NODE_ELEMENT && (p_simple.pseudo == PSEUDO_NTH_CHILD || p_simple.pseudo == PSEUDO_NTH_LAST_CHILD)) {
				// The position among the siblings, from a cache the Dom keeps for the whole pass (a walk is quadratic on a long list).
				int32_t from_start = 0, from_end = 0;
				p_dom.get_element_sibling_position(p_element, from_start, from_end);
				return _anb_matches(p_simple.nth_a(), p_simple.nth_b(), p_simple.pseudo == PSEUDO_NTH_CHILD ? from_start : from_end);
			}
			const bool from_end = p_simple.pseudo == PSEUDO_NTH_LAST_CHILD || p_simple.pseudo == PSEUDO_NTH_LAST_OF_TYPE;
			const bool of_type = p_simple.pseudo == PSEUDO_NTH_OF_TYPE || p_simple.pseudo == PSEUDO_NTH_LAST_OF_TYPE;
			if (of_type && !p_simple.argument()) {
				int32_t type_start = 0, type_end = 0;
				if (p_dom.get_element_type_position(p_element, type_start, type_end)) {
					return _anb_matches(p_simple.nth_a(), p_simple.nth_b(), from_end ? type_end : type_start);
				}
			}
			if (p_simple.argument() && !css_selector_list_matches(*p_simple.argument(), p_dom, p_element, p_scope)) {
				return false;
			}
			if (p_simple.argument() && !of_type && node.type == NODE_ELEMENT && !node.internal && node.parent != INVALID_NODE && _pass_active(p_dom)) {
				NthOfKey key;
				key.simple = &p_simple;
				key.parent = node.parent;
				key.scope = p_scope;
				HashMap<NthOfKey, NthOfPlaces>::Iterator it = g_pass_nth_of.find(key);
				if (!it) {
					NthOfPlaces places;
					for (NodeId n = p_dom.get(node.parent).first_child; n != INVALID_NODE; n = p_dom.get(n).next_sibling) {
						const Node &sn = p_dom.get(n);
						if (sn.type != NODE_ELEMENT || sn.internal) {
							continue;
						}
						p_dom.note_sibling_scan(1);
						if (css_selector_list_matches(*p_simple.argument(), p_dom, n, p_scope)) {
							places.start.insert(n, ++places.total);
						}
					}
					if (!g_budget_exhausted) {
						it = g_pass_nth_of.insert(key, places); // (not when the walk was cut short: that answer is not known)
					}
				}
				if (it) {
					const int32_t *start = it->value.start.getptr(p_element);
					if (start) {
						return _anb_matches(p_simple.nth_a(), p_simple.nth_b(), from_end ? it->value.total - *start + 1 : *start);
					}
				}
			}
			int32_t position = 1;
			for (NodeId n = from_end ? _next_element(p_dom, p_element) : _prev_element(p_dom, p_element); n != INVALID_NODE; n = from_end ? _next_element(p_dom, n) : _prev_element(p_dom, n)) {
				p_dom.note_sibling_scan(1);
				if (of_type && p_dom.get(n).tag != node.tag) {
					continue;
				}
				if (p_simple.argument() && !css_selector_list_matches(*p_simple.argument(), p_dom, n, p_scope)) {
					continue;
				}
				position++;
			}
			return _anb_matches(p_simple.nth_a(), p_simple.nth_b(), position);
		}
		case PSEUDO_HOVER:
			return node.state & STATE_HOVER;
		case PSEUDO_ACTIVE:
			return node.state & STATE_ACTIVE;
		case PSEUDO_FOCUS:
			return node.state & STATE_FOCUS;
		case PSEUDO_FOCUS_VISIBLE:
			return node.state & STATE_FOCUS_VISIBLE;
		case PSEUDO_FOCUS_WITHIN:
			return node.state & STATE_FOCUS_WITHIN;
		case PSEUDO_CHECKED:
			return node.state & STATE_CHECKED;
		case PSEUDO_TARGET:
			return node.state & STATE_TARGET;
		case PSEUDO_GAMEPAD:
			return node.state & STATE_GAMEPAD;
		case PSEUDO_NATIVE:
		case PSEUDO_NATIVE_AUTO:
		case PSEUDO_NATIVE_BASE:
		case PSEUDO_THEMED:
		case PSEUDO_VERTICAL:
		case PSEUDO_VERTICAL_LR:
		case PSEUDO_DARK:
			return true; // The style engine decides whether this rule applies (appearance).
		case PSEUDO_OPEN:
			return node.state & STATE_OPEN;
		case PSEUDO_POPOVER_OPEN:
			return node.state & STATE_POPOVER_OPEN;
		case PSEUDO_TOP_LAYER:
			return node.state & STATE_TOP_LAYER;
		case PSEUDO_INVALID:
			return node.state & STATE_INVALID;
		case PSEUDO_VALID:
			return _is_validation_candidate(p_dom, p_element) && !(node.state & STATE_INVALID);
		case PSEUDO_USER_INVALID:
			return node.state & STATE_USER_INVALID;
		case PSEUDO_USER_VALID:
			return node.state & STATE_USER_VALID;
		case PSEUDO_OUT_OF_RANGE:
			return node.state & STATE_OUT_OF_RANGE;
		case PSEUDO_IN_RANGE:
			return _has_range_limits(p_dom, p_element) && !(node.state & STATE_OUT_OF_RANGE);
		case PSEUDO_INDETERMINATE:
			return node.state & STATE_INDETERMINATE;
		case PSEUDO_SELECTED:
			return node.state & STATE_SELECTED;
		case PSEUDO_TODAY:
			return p_dom.has_attribute(p_element, SEL_ATTR("data-godot-today"));
		case PSEUDO_OUTSIDE:
			return p_dom.has_attribute(p_element, SEL_ATTR("data-godot-outside"));
		case PSEUDO_REQUIRED:
			return (node.tag == "input" || node.tag == "select" || node.tag == "textarea") && p_dom.has_attribute(p_element, SEL_ATTR("required"));
		case PSEUDO_OPTIONAL:
			return (node.tag == "input" || node.tag == "select" || node.tag == "textarea") && !p_dom.has_attribute(p_element, SEL_ATTR("required"));
		case PSEUDO_READ_WRITE:
			return _is_read_write(p_dom, p_element);
		case PSEUDO_READ_ONLY:
			return !_is_read_write(p_dom, p_element);
		case PSEUDO_DEFAULT:
			return (node.tag == "input" && p_dom.has_attribute(p_element, SEL_ATTR("checked"))) || (node.tag == "option" && p_dom.has_attribute(p_element, SEL_ATTR("selected")));
		case PSEUDO_DRAGGING:
			return node.state & STATE_DRAGGING;
		case PSEUDO_DROP_TARGET:
			return node.state & STATE_DROP_TARGET;
		case PSEUDO_DRAG_IMAGE:
			return node.state & STATE_DRAG_IMAGE;
		case PSEUDO_MODAL:
			return node.state & STATE_MODAL;
		case PSEUDO_HOLDING:
			return node.state & STATE_HOLDING;
		case PSEUDO_INERT: {
			static const AttrName inert("inert");
			for (NodeId n = p_element; n != INVALID_NODE && p_dom.get(n).type == NODE_ELEMENT; n = p_dom.get(n).parent) {
				if ((p_dom.get(n).state & STATE_INERT) || p_dom.has_attribute(n, inert)) {
					return true;
				}
			}
			return false;
		}
		case PSEUDO_DEVICE: {
			const NodeId root = p_dom.get_document_element();
			if (root == INVALID_NODE) {
				return false;
			}
			const uint32_t state = p_dom.get(root).state;
			const uint32_t families = STATE_FAMILY_XBOX | STATE_FAMILY_PLAYSTATION | STATE_FAMILY_SWITCH;
			return ((p_simple.value() == "keyboard" || p_simple.value() == "mouse") && (state & STATE_DEVICE_KEYBOARD)) || (p_simple.value() == "gamepad" && (state & STATE_DEVICE_GAMEPAD)) || (p_simple.value() == "touch" && (state & STATE_DEVICE_TOUCH)) || (p_simple.value() == "xbox" && (state & STATE_FAMILY_XBOX)) || (p_simple.value() == "playstation" && (state & STATE_FAMILY_PLAYSTATION)) || (p_simple.value() == "switch" && (state & STATE_FAMILY_SWITCH)) || (p_simple.value() == "generic" && (state & STATE_DEVICE_GAMEPAD) && !(state & families));
		}
		case PSEUDO_DISABLED:
			return (node.state & STATE_DISABLED) || (_is_form_control(node.tag) && p_dom.has_attribute(p_element, SEL_ATTR("disabled")));
		case PSEUDO_ENABLED:
			return _is_form_control(node.tag) && !(node.state & STATE_DISABLED) && !p_dom.has_attribute(p_element, SEL_ATTR("disabled"));
		case PSEUDO_NOT:
			return !p_simple.argument() || !css_selector_list_matches(*p_simple.argument(), p_dom, p_element, p_scope);
		case PSEUDO_IS:
		case PSEUDO_WHERE:
			return p_simple.argument() && css_selector_list_matches(*p_simple.argument(), p_dom, p_element, p_scope);
		case PSEUDO_HAS: {
			g_has_evaluations++;
			if (!p_simple.argument()) {
				return false;
			}
			bool found = false;
			g_has_depth++;
			for (const Selector &relative : p_simple.argument()->selectors) {
				if (!relative.compounds.is_empty() && _has_match_from(relative, 0, p_dom, p_element, p_scope)) {
					found = true;
					break;
				}
			}
			g_has_depth--;
			return found;
		}
		case PSEUDO_LINK:
			return (node.tag == "a" || node.tag == "area" || node.tag == "link") && p_dom.has_attribute(p_element, SEL_ATTR("href"));
		case PSEUDO_VISITED:
		case PSEUDO_HOST:
		case PSEUDO_AUTOFILL:
			return false;
		case PSEUDO_PLACEHOLDER_SHOWN: {
			if (node.tag != "input" && node.tag != "textarea") {
				return false;
			}
			const String *placeholder = p_dom.get_attribute(p_element, SEL_ATTR("placeholder"));
			if (!placeholder || placeholder->is_empty()) {
				return false;
			}
			if (node.tag == "textarea") {
				return p_dom.get_text_content(p_element).is_empty();
			}
			const String *value = p_dom.get_attribute(p_element, SEL_ATTR("value"));
			return !value || value->is_empty();
		}
		case PSEUDO_LANG: {
			for (NodeId n = p_element; n != INVALID_NODE; n = p_dom.get(n).parent) {
				if (p_dom.get(n).type != NODE_ELEMENT) {
					continue;
				}
				const String *lang = p_dom.get_attribute(n, SEL_ATTR("lang"));
				if (!lang) {
					continue;
				}
				const String actual = lang->to_lower();
				const Vector<String> wanted = p_simple.value().to_lower().split(",");
				for (const String &w : wanted) {
					if (actual == w || (!w.is_empty() && actual.begins_with(w + "-"))) {
						return true;
					}
				}
				return false;
			}
			return false;
		}
		case PSEUDO_ACTIVE_VT:
		case PSEUDO_ACTIVE_VT_TYPE: {
			// Only the document element has an active view transition; the elements the transition adds stand for its pseudo-elements, which
			// `html:active-view-transition-type(x)::view-transition-old(root)` reads it from.
			const NodeId root = p_dom.get_document_element();
			if (root == INVALID_NODE || !(p_dom.get(root).state & STATE_VT_ACTIVE)) {
				return false;
			}
			if (p_element != root && !String(node.tag).begins_with("godot-vt") && node.tag != StringName("godot-view-transition")) {
				return false;
			}
			if (p_simple.pseudo == PSEUDO_ACTIVE_VT) {
				return true;
			}
			for (const String &wanted : p_simple.value().split(",")) {
				for (const String &type : p_dom.get_view_transition_types()) {
					if (type == wanted) {
						return true;
					}
				}
			}
			return false;
		}
		case PSEUDO_DIR: {
			return (_resolved_direction_is_rtl(p_dom, p_element) ? String("rtl") : String("ltr")) == p_simple.value();
		}
		case PSEUDO_SB_HORIZONTAL:
		case PSEUDO_SB_VERTICAL:
		case PSEUDO_SB_START:
		case PSEUDO_SB_END:
		case PSEUDO_SB_DECREMENT:
		case PSEUDO_SB_INCREMENT:
		case PSEUDO_SB_NO_BUTTON:
		case PSEUDO_SB_SINGLE_BUTTON:
		case PSEUDO_SB_DOUBLE_BUTTON:
		case PSEUDO_SB_CORNER_PRESENT:
		case PSEUDO_SB_WINDOW_INACTIVE:
			// Scrollbar states are matched by _match_scrollbar_state(); on an element they never match.
			return false;
	}
	return false;
}

static bool _match_attribute(const SimpleSelector &p_simple, const Dom &p_dom, NodeId p_element) {
	const String *actual = p_dom.get_attribute_lowered(p_element, p_simple.name); // (the parser lowered the name)
	if (!actual) {
		return false;
	}
	if (p_simple.attr_op == ATTR_EXISTS) {
		return true;
	}
	const String a = p_simple.case_insensitive ? actual->to_lower() : *actual;
	const String v = p_simple.case_insensitive ? p_simple.value().to_lower() : p_simple.value();
	switch (p_simple.attr_op) {
		case ATTR_EQUALS:
			return a == v;
		case ATTR_INCLUDES: {
			if (v.is_empty()) {
				return false;
			}
			for (int k = 0; k < v.length(); k++) {
				const char32_t c = v[k];
				if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f') {
					return false;
				}
			}
			const Vector<String> words = a.split_spaces();
			for (const String &w : words) {
				if (w == v) {
					return true;
				}
			}
			return false;
		}
		case ATTR_DASH_MATCH:
			return a == v || a.begins_with(v + "-");
		case ATTR_PREFIX:
			return !v.is_empty() && a.begins_with(v);
		case ATTR_SUFFIX:
			return !v.is_empty() && a.ends_with(v);
		case ATTR_SUBSTRING:
			return !v.is_empty() && a.contains(v);
		default:
			return false;
	}
}

static uint32_t g_scrollbar_match_state = 0;

// :hover, :active and the scrollbar states of a compound that has a scrollbar pseudo-element are about the part, not the element.
static bool _match_scrollbar_state(const SimpleSelector &p_simple, bool p_in_scrollbar) {
	uint32_t bit = 0;
	switch (p_simple.pseudo) {
		case PSEUDO_HOVER:
			bit = p_in_scrollbar ? (uint32_t)SB_STATE_HOVER : 0;
			break;
		case PSEUDO_ACTIVE:
			bit = p_in_scrollbar ? (uint32_t)SB_STATE_ACTIVE : 0;
			break;
		case PSEUDO_SB_HORIZONTAL:
			bit = SB_STATE_HORIZONTAL;
			break;
		case PSEUDO_SB_VERTICAL:
			bit = SB_STATE_VERTICAL;
			break;
		case PSEUDO_SB_START:
		case PSEUDO_SB_DECREMENT:
			bit = SB_STATE_START;
			break;
		case PSEUDO_SB_END:
		case PSEUDO_SB_INCREMENT:
			bit = SB_STATE_END;
			break;
		case PSEUDO_SB_NO_BUTTON:
			bit = SB_STATE_NO_BUTTON;
			break;
		case PSEUDO_SB_SINGLE_BUTTON:
			bit = SB_STATE_SINGLE_BUTTON;
			break;
		case PSEUDO_SB_DOUBLE_BUTTON:
			bit = SB_STATE_DOUBLE_BUTTON;
			break;
		case PSEUDO_SB_CORNER_PRESENT:
			bit = SB_STATE_CORNER_PRESENT;
			break;
		default:
			return false; // :window-inactive: a game window is never inactive
	}
	return bit != 0 && (g_scrollbar_match_state & bit) != 0;
}

static bool _match_compound(const CompoundSelector &p_compound, const Dom &p_dom, NodeId p_element, NodeId p_scope) {
	const Node &node = p_dom.get(p_element);
	if (g_match_depth <= 1 && g_has_depth == 0 && p_dom.is_quirks_mode()) {
		// The :active and :hover quirk: in quirks mode a compound selector that holds nothing but :hover or :active (and `*`) matches
		// links only. Selectors inside :is(), :not() and the like are not subject to it.
		bool state = false;
		bool other = false;
		for (const SimpleSelector &s : p_compound.simple) {
			if (s.type == SEL_PSEUDO_CLASS && (s.pseudo == PSEUDO_HOVER || s.pseudo == PSEUDO_ACTIVE)) {
				state = true;
			} else if (s.type != SEL_UNIVERSAL) {
				other = true;
			}
		}
		if (state && !other && !((node.tag == "a" || node.tag == "area" || node.tag == "link") && p_dom.has_attribute(p_element, SEL_ATTR("href")))) {
			return false;
		}
	}
	bool in_scrollbar = false;
	for (const SimpleSelector &s : p_compound.simple) {
		if (s.type == SEL_PSEUDO_ELEMENT && s.pseudo_element >= PSEUDO_ELEMENT_SCROLLBAR) {
			in_scrollbar = true;
		}
	}
	for (const SimpleSelector &s : p_compound.simple) {
		switch (s.type) {
			case SEL_UNIVERSAL:
				break;
			case SEL_TYPE:
				if (node.tag != s.name) {
					return false;
				}
				break;
			case SEL_ID:
				// In quirks mode ids and classes match without regard to case (Quirks Mode Standard, "The class and id selectors").
				if (node.id != s.name && !(p_dom.is_quirks_mode() && String(node.id).nocasecmp_to(String(s.name)) == 0)) {
					return false;
				}
				break;
			case SEL_CLASS:
				if (!p_dom.has_class(p_element, s.name)) {
					bool found = false;
					if (p_dom.is_quirks_mode()) {
						const String wanted = String(s.name);
						for (const StringName &c : node.classes) {
							if (String(c).nocasecmp_to(wanted) == 0) {
								found = true;
								break;
							}
						}
					}
					if (!found) {
						return false;
					}
				}
				break;
			case SEL_ATTRIBUTE:
				if (!_match_attribute(s, p_dom, p_element)) {
					return false;
				}
				break;
			case SEL_PSEUDO_CLASS:
				if (in_scrollbar || (s.pseudo >= PSEUDO_SB_HORIZONTAL && s.pseudo <= PSEUDO_SB_WINDOW_INACTIVE)) {
					if (!_match_scrollbar_state(s, in_scrollbar)) {
						return false;
					}
					break;
				}
				if (!_match_pseudo_class(s, p_dom, p_element, p_scope)) {
					return false;
				}
				break;
			case SEL_PSEUDO_ELEMENT:
				break; // The style engine asks for the pseudo-element separately (Selector::pseudo_element).
		}
	}
	return true;
}

// The compound of the selector that starts at simple selector p_start must match p_element; then the combinator to its left is tried from there.
// A selector such as `a b c d e f g` tried against a deep tree backtracks through every combination of ancestors. Each match
// (outermost call; :is() and friends nest) gets this many steps, then it fails: a hostile stylesheet costs a wrong answer for
// itself, not a frozen game.

static bool _matches_selector(const Selector &p_selector, int p_start, const Dom &p_dom, NodeId p_element, NodeId p_scope) {
	if (++g_match_steps > MAX_MATCH_STEPS) {
		g_budget_exhausted = true;
		return false;
	}
	const CompoundSelector compound = p_selector.compounds.at_start(p_start);
	if (!_match_compound(compound, p_dom, p_element, p_scope)) {
		return false;
	}
	if (p_start == 0) {
		return true;
	}
	const int left = p_selector.compounds.prev_start(p_start); // the compound to the left
	switch (compound.combinator) {
		case COMBINATOR_CHILD: {
			const NodeId parent = p_dom.get(p_element).parent;
			return parent != INVALID_NODE && p_dom.get(parent).type == NODE_ELEMENT && _matches_selector(p_selector, left, p_dom, parent, p_scope);
		}
		case COMBINATOR_DESCENDANT: {
			for (NodeId a = p_dom.get(p_element).parent; a != INVALID_NODE && p_dom.get(a).type == NODE_ELEMENT; a = p_dom.get(a).parent) {
				if (_matches_selector(p_selector, left, p_dom, a, p_scope)) {
					return true;
				}
			}
			return false;
		}
		case COMBINATOR_NEXT_SIBLING: {
			g_sibling_combinator_steps++;
			const NodeId prev = _prev_element(p_dom, p_element);
			return prev != INVALID_NODE && _matches_selector(p_selector, left, p_dom, prev, p_scope);
		}
		case COMBINATOR_SUBSEQUENT_SIBLING: {
			g_sibling_combinator_steps++;
			for (NodeId s = _prev_element(p_dom, p_element); s != INVALID_NODE; s = _prev_element(p_dom, s)) {
				if (_matches_selector(p_selector, left, p_dom, s, p_scope)) {
					return true;
				}
			}
			return false;
		}
		case COMBINATOR_NONE:
			return false;
	}
	return false;
}

} // namespace

Vector<String> css_get_pseudo_class_names() {
	return SelectorParser::get_pseudo_class_names();
}

Vector<String> css_get_device_names() {
	Vector<String> names;
	for (const char *const *d = SelectorParser::get_device_names(); *d; d++) {
		names.push_back(*d);
	}
	return names;
}

void css_set_scrollbar_match_state(uint32_t p_state) {
	g_scrollbar_match_state = p_state;
}

CssSelectorLimitScope::CssSelectorLimitScope(int32_t p_max) :
		previous(g_selector_complexity_limit) {
	g_selector_complexity_limit = p_max;
}

CssSelectorLimitScope::~CssSelectorLimitScope() {
	g_selector_complexity_limit = previous;
}

int32_t css_selector_complexity_failure() {
	return g_selector_complexity_hit;
}

bool css_parse_selector_list_range(const CssTokenList &p_tokens, int p_begin, int p_end, SelectorList &r_list, const SelectorList *p_parent) {
	r_list.selectors.clear();
	g_selector_complexity_hit = 0;
	ERR_FAIL_COND_V(p_begin < 0 || p_end > p_tokens.size() || p_begin > p_end, false);
	SelectorParser parser(p_tokens.ptr(), p_begin, p_end, p_parent);
	if (!parser.parse_list(r_list, false)) {
		return false;
	}
	if (g_selector_complexity_limit > 0) {
		for (const Selector &sel : r_list.selectors) {
			SelectorList one;
			one.selectors.push_back(sel);
			if (_selector_complexity(one, g_selector_complexity_limit) > g_selector_complexity_limit) {
				r_list.selectors.clear();
				g_selector_complexity_hit = g_selector_complexity_limit;
				return false; // "invalid selector, rule ignored"
			}
		}
	}
	return true;
}

Ref<RefCounted> css_new_selector_list_holder(SelectorList *&r_list) {
	Ref<CssSelectorListHolder> holder;
	holder.instantiate();
	r_list = &holder->list;
	return holder;
}

void css_make_nesting_selector(const SelectorList &p_parent, SelectorList &r_list) {
	r_list.selectors.clear();
	Ref<CssSelectorListHolder> holder;
	holder.instantiate();
	holder->list = p_parent;

	SimpleSelector simple;
	simple.type = SEL_PSEUDO_CLASS;
	simple.pseudo = PSEUDO_IS;
	simple.set_extra(holder);

	Selector selector;
	CompoundBuild compound;
	compound.simple.push_back(simple);
	selector.compounds.push_back(compound);
	selector.specificity = _max_specificity(&holder->list);
	r_list.selectors.push_back(selector);
}

bool css_parse_selector_list(const CssTokenList &p_tokens, SelectorList &r_list) {
	int count = p_tokens.size();
	if (count > 0 && p_tokens[count - 1].type == CSS_TOKEN_EOF) {
		count--;
	}
	return css_parse_selector_list_range(p_tokens, 0, count, r_list, nullptr);
}

bool css_parse_selector_list(const String &p_text, SelectorList &r_list) {
	CssTokenList tokens;
	css_tokenize(p_text, tokens);
	return css_parse_selector_list(tokens, r_list);
}

// A script that asks for the same few selectors every frame (query_selector(".line") in a _process()) parses each of them once.
static Mutex g_selector_cache_mutex;
static HashMap<String, SelectorList> g_selector_caches[2]; // two generations: what was asked for lately, and what was asked for before that
static int g_selector_cache_current = 0;

static thread_local uint64_t g_selector_cache_parses = 0;

uint64_t css_selector_cache_parse_count() {
	return g_selector_cache_parses;
}

bool css_parse_selector_list_cached(const String &p_text, SelectorList &r_list) {
	{
		MutexLock lock(g_selector_cache_mutex);
		HashMap<String, SelectorList> &current = g_selector_caches[g_selector_cache_current];
		HashMap<String, SelectorList>::Iterator it = current.find(p_text);
		if (it) {
			r_list = it->value;
			return true;
		}
		it = g_selector_caches[1 - g_selector_cache_current].find(p_text);
		if (it) {
			r_list = it->value;
			if (current.size() < 256) {
				current.insert(p_text, r_list); // asked for again: it stays
			}
			return true;
		}
	}
	g_selector_cache_parses++;
	if (!css_parse_selector_list(p_text, r_list)) {
		return false;
	}
	MutexLock lock(g_selector_cache_mutex);
	if (g_selector_caches[g_selector_cache_current].size() >= 256) {
		// (selectors built from data: the cache must not grow without end) The oldest 256 go, not the lot: a script that cycles through
		// a few hundred selectors does not parse each of them every time round.
		g_selector_cache_current = 1 - g_selector_cache_current;
		g_selector_caches[g_selector_cache_current].clear();
	}
	g_selector_caches[g_selector_cache_current].insert(p_text, r_list);
	return true;
}

void css_selector_cache_clear() {
	MutexLock lock(g_selector_cache_mutex);
	g_selector_caches[0].clear();
	g_selector_caches[1].clear();
}

bool css_selector_matches(const Selector &p_selector, const Dom &p_dom, NodeId p_element, NodeId p_scope) {
	if (!p_dom.is_alive(p_element) || p_dom.get(p_element).type != NODE_ELEMENT || p_selector.compounds.is_empty()) {
		return false;
	}
	if (p_dom.get(p_element).internal && (g_match_depth == 0 || g_has_depth > 0)) {
		// A part of a control answers only to the selectors that name it (`::-webkit-slider-thumb`), not to `*` or `:not(.a)`. This is said of
		// the selector the style engine asks about, and of the candidates a :has() looks through; the argument of a :not() or :is() on
		// the part itself (`::-webkit-slider-thumb:not(:hover)`) is a test of the part, which the selector around it has accepted already.
		bool names_part = false;
		for (const SimpleSelector &ss : p_selector.compounds.back().simple) {
			if (ss.type == SEL_TYPE && ss.name == p_dom.get(p_element).tag) {
				names_part = true;
			}
		}
		if (!names_part) {
			return false;
		}
	}
	const bool outermost = g_match_depth++ == 0;
	if (outermost) {
		g_match_steps = 0;
		g_budget_exhausted = false;
	}
	bool result = _matches_selector(p_selector, p_selector.compounds.subject_start(), p_dom, p_element, p_scope);
	g_match_depth--;
	if (outermost) {
		result = _finish_match(result);
	}
	return result;
}

bool css_simple_selector_matches(const SimpleSelector &p_simple, const Dom &p_dom, NodeId p_element) {
	if (!p_dom.is_alive(p_element) || p_dom.get(p_element).type != NODE_ELEMENT) {
		return false;
	}
	switch (p_simple.type) {
		case SEL_ATTRIBUTE:
			return _match_attribute(p_simple, p_dom, p_element);
		case SEL_PSEUDO_CLASS: {
			const bool outermost = g_match_depth++ == 0;
			if (outermost) {
				g_match_steps = 0;
				g_budget_exhausted = false;
			}
			bool result = _match_pseudo_class(p_simple, p_dom, p_element, INVALID_NODE);
			g_match_depth--;
			if (outermost) {
				result = _finish_match(result);
			}
			return result;
		}
		default:
			return false;
	}
}

uint32_t css_selector_sibling_combinator_steps() {
	return g_sibling_combinator_steps;
}

uint32_t css_selector_has_evaluations() {
	return g_has_evaluations;
}

CssSelectorPass::CssSelectorPass(const Dom &p_dom) {
	if (g_pass_depth++ == 0) {
		g_pass_dom = &p_dom;
		g_pass_version = p_dom.get_version();
		g_pass_last_match.clear();
		g_pass_subtree_has.clear();
		g_pass_nth_of.clear();
	}
}

CssSelectorPass::~CssSelectorPass() {
	if (--g_pass_depth == 0) {
		g_pass_dom = nullptr;
		g_pass_last_match.clear();
		g_pass_subtree_has.clear();
		g_pass_nth_of.clear();
	}
}

uint64_t css_selector_has_candidate_steps() {
	return g_has_candidate_steps;
}

void css_selector_pass_set_enabled(bool p_enabled) {
	g_pass_enabled = p_enabled;
}

uint32_t css_selector_budget_exhaustions() {
	return g_budget_exhaustions;
}

bool css_has_relative_matches(const SelectorList &p_list, const Dom &p_dom, NodeId p_anchor, NodeId p_scope) {
	if (!p_dom.is_alive(p_anchor) || p_dom.get(p_anchor).type != NODE_ELEMENT) {
		return false;
	}
	const bool outermost = g_match_depth++ == 0;
	if (outermost) {
		g_match_steps = 0;
		g_budget_exhausted = false;
	}
	bool found = false;
	g_has_depth++;
	for (const Selector &relative : p_list.selectors) {
		if (!relative.compounds.is_empty() && _has_match_from(relative, 0, p_dom, p_anchor, p_scope)) {
			found = true;
			break;
		}
	}
	g_has_depth--;
	g_match_depth--;
	return outermost ? _finish_match(found) : found;
}

bool css_selector_list_matches(const SelectorList &p_list, const Dom &p_dom, NodeId p_element, NodeId p_scope) {
	for (const Selector &s : p_list.selectors) {
		if (css_selector_matches(s, p_dom, p_element, p_scope)) {
			return true;
		}
	}
	return false;
}

} // namespace HtmlUI
