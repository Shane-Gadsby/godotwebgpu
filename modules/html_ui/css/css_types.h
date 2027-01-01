/**************************************************************************/
/*  css_types.h                                                           */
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

#include "../dom/html_dom.h"

#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "core/templates/vector.h"

// CSS syntax (CSS Syntax Level 3) tokens, the stylesheet AST and parsed selectors.
// Contract file: changing a declaration here needs the lead's agreement (modules/html_ui/DESIGN.md).

namespace HtmlUI {

enum CssTokenType : uint8_t {
	CSS_TOKEN_IDENT,
	CSS_TOKEN_FUNCTION, // value = name, without "(". The function's arguments follow as tokens up to the matching CSS_TOKEN_CLOSE_PAREN.
	CSS_TOKEN_AT_KEYWORD,
	CSS_TOKEN_HASH, // value without '#'; hash_is_id per spec.
	CSS_TOKEN_STRING,
	CSS_TOKEN_BAD_STRING,
	CSS_TOKEN_URL,
	CSS_TOKEN_BAD_URL,
	CSS_TOKEN_DELIM, // value = the one code point.
	CSS_TOKEN_NUMBER,
	CSS_TOKEN_PERCENTAGE,
	CSS_TOKEN_DIMENSION, // number + unit (lower-cased).
	CSS_TOKEN_WHITESPACE,
	CSS_TOKEN_CDO,
	CSS_TOKEN_CDC,
	CSS_TOKEN_COLON,
	CSS_TOKEN_SEMICOLON,
	CSS_TOKEN_COMMA,
	CSS_TOKEN_OPEN_SQUARE,
	CSS_TOKEN_CLOSE_SQUARE,
	CSS_TOKEN_OPEN_PAREN,
	CSS_TOKEN_CLOSE_PAREN,
	CSS_TOKEN_OPEN_CURLY,
	CSS_TOKEN_CLOSE_CURLY,
	CSS_TOKEN_EOF,
};

struct CssToken {
	CssTokenType type = CSS_TOKEN_EOF;
	bool number_is_integer = false;
	bool hash_is_id = false;
	double number = 0.0;
	String value; // Ident/function/at-keyword name, string contents, url, unit, delim code point; for NUMBER and PERCENTAGE the number as written ("+5", "1.50").
	SourceSpan span;
};

typedef Vector<CssToken> CssTokenList;

struct CssDeclaration {
	StringName name; // Lower-cased, except custom properties ("--foo"), which keep their case.
	CssTokenList value; // Trimmed of whitespace and of "!important".
	bool important = false;
	SourceSpan span; // Whole declaration, through its ';' if present.
	SourceSpan value_span;
};

// ---- Selectors (Selectors Level 4 subset) ----

enum SimpleSelectorType : uint8_t {
	SEL_UNIVERSAL,
	SEL_TYPE, // name = tag
	SEL_ID,
	SEL_CLASS,
	SEL_ATTRIBUTE, // name, attr_op, value, case_insensitive
	SEL_PSEUDO_CLASS, // pseudo, plus argument for nth-*, :not(), :is(), :where(), :lang(), :dir()
	SEL_PSEUDO_ELEMENT, // ::before, ::after, ::placeholder, ::selection, ::marker (on the compound's subject)
};

enum AttributeOp : uint8_t {
	ATTR_EXISTS,
	ATTR_EQUALS, // =
	ATTR_INCLUDES, // ~=
	ATTR_DASH_MATCH, // |=
	ATTR_PREFIX, // ^=
	ATTR_SUFFIX, // $=
	ATTR_SUBSTRING, // *=
};

enum PseudoClass : uint8_t {
	PSEUDO_NONE,
	PSEUDO_ROOT,
	PSEUDO_EMPTY,
	PSEUDO_FIRST_CHILD,
	PSEUDO_LAST_CHILD,
	PSEUDO_ONLY_CHILD,
	PSEUDO_FIRST_OF_TYPE,
	PSEUDO_LAST_OF_TYPE,
	PSEUDO_ONLY_OF_TYPE,
	PSEUDO_NTH_CHILD,
	PSEUDO_NTH_LAST_CHILD,
	PSEUDO_NTH_OF_TYPE,
	PSEUDO_NTH_LAST_OF_TYPE,
	PSEUDO_HOVER,
	PSEUDO_ACTIVE,
	PSEUDO_FOCUS,
	PSEUDO_FOCUS_VISIBLE,
	PSEUDO_FOCUS_WITHIN,
	PSEUDO_CHECKED,
	PSEUDO_DISABLED,
	PSEUDO_ENABLED,
	PSEUDO_TARGET,
	PSEUDO_NOT,
	PSEUDO_IS,
	PSEUDO_WHERE,
	PSEUDO_LINK,
	PSEUDO_VISITED,
	PSEUDO_PLACEHOLDER_SHOWN,
	PSEUDO_LANG,
	PSEUDO_DIR,
	PSEUDO_GAMEPAD, // -godot-gamepad: focus moved by gamepad navigation (extension, prefixed in CSS as :-godot-gamepad).
	PSEUDO_DRAGGING, // -godot-dragging: the source element of a drag.
	PSEUDO_DROP_TARGET, // -godot-drop-target: the element a dragover was accepted on.
	PSEUDO_DRAG_IMAGE, // -godot-drag-image: matches while the drag image of the source is captured, to style the ghost.
	PSEUDO_INERT, // -godot-inert: the element, or an ancestor, is inert (the `inert` attribute, a modal dialog, a covered screen).
	PSEUDO_MODAL, // modal: a dialog shown with showModal().
	PSEUDO_HOLDING, // -godot-holding: a hold-to-confirm element being held.
	PSEUDO_DEVICE, // -godot-device(keyboard | mouse | gamepad | touch | xbox | playstation | switch | generic): the input device last used, and the family of the pad (the document element's STATE_DEVICE_* and STATE_FAMILY_* bits).
	PSEUDO_ACTIVE_VT, // :active-view-transition: the document element (and the elements of the transition's pseudo-elements) while a view transition is active.
	PSEUDO_ACTIVE_VT_TYPE, // :active-view-transition-type(a, b): the same, when the transition has one of the types.
	PSEUDO_SCOPE, // :scope; also what a top-level '&' means.
	PSEUDO_HAS, // :has(<relative selector list>): argument's selectors are relative, compounds[0].combinator relates to the anchor.
	PSEUDO_NATIVE, // :-godot-native: only in the user agent sheet; the rule is the native look, dropped when `appearance: none`.
	PSEUDO_NATIVE_AUTO, // :-godot-native-auto: the native look of appearance: auto only (a classic select's list)
	PSEUDO_NATIVE_BASE, // :-godot-native-base: the look of appearance: base-select only
	PSEUDO_DARK, // :-godot-dark: only in the user agent sheet, on a pseudo-element or a part: its originating element has a dark colour scheme
	PSEUDO_VERTICAL_LR, // :-godot-vertical-lr: the same, for vertical-lr only (the frame is a reflection, not a quarter turn)
	PSEUDO_VERTICAL, // :-godot-vertical: only in the user agent sheet, on a pseudo-element or a part: its originating element runs down the page (a vertical writing mode)
	PSEUDO_THEMED, // :-godot-themed: the native look of a control Chrome's theme gives up on once the author styles its border or background
	PSEUDO_OPEN, // :open (a select's picker is showing)
	PSEUDO_POPOVER_OPEN, // :popover-open (a popover that is showing)
	PSEUDO_TOP_LAYER, // :-godot-top-layer: the element is in the top layer
	PSEUDO_REQUIRED,
	PSEUDO_OPTIONAL,
	PSEUDO_READ_ONLY,
	PSEUDO_READ_WRITE,
	PSEUDO_VALID,
	PSEUDO_INVALID,
	PSEUDO_USER_VALID,
	PSEUDO_USER_INVALID,
	PSEUDO_IN_RANGE,
	PSEUDO_OUT_OF_RANGE,
	PSEUDO_INDETERMINATE,
	PSEUDO_DEFAULT,
	PSEUDO_SELECTED, // :-godot-selected (the chosen day of a calendar, the selected option of a list box)
	PSEUDO_TODAY, // :-godot-today
	PSEUDO_OUTSIDE, // :-godot-outside (a day of the neighbouring month)
	PSEUDO_AUTOFILL, // :autofill and :-webkit-autofill: the engine fills no field in, so it never matches
	PSEUDO_HOST, // :host and :host(<selector>): valid in a document, where nothing is a shadow host, so it never matches (a component's :host is rewritten before this)
	// The states of a scrollbar part (::-webkit-scrollbar and friends); they match only in a compound with such a pseudo-element,
	// against the state the view asks for (css_set_scrollbar_match_state()).
	PSEUDO_SB_HORIZONTAL,
	PSEUDO_SB_VERTICAL,
	PSEUDO_SB_START,
	PSEUDO_SB_END,
	PSEUDO_SB_DECREMENT,
	PSEUDO_SB_INCREMENT,
	PSEUDO_SB_NO_BUTTON,
	PSEUDO_SB_SINGLE_BUTTON,
	PSEUDO_SB_DOUBLE_BUTTON,
	PSEUDO_SB_CORNER_PRESENT,
	PSEUDO_SB_WINDOW_INACTIVE,
};

enum PseudoElement : uint8_t {
	PSEUDO_ELEMENT_NONE,
	PSEUDO_ELEMENT_BEFORE,
	PSEUDO_ELEMENT_AFTER,
	PSEUDO_ELEMENT_PLACEHOLDER,
	PSEUDO_ELEMENT_SELECTION,
	PSEUDO_ELEMENT_MARKER,
	PSEUDO_ELEMENT_FIRST_LINE, // ::first-line: styles the first formatted line of a block container (box_tree/inline layout apply it)
	PSEUDO_ELEMENT_FIRST_LETTER, // ::first-letter: the first typographic letter unit; a float makes a drop cap
	PSEUDO_ELEMENT_SEARCH_TEXT, // ::search-text: a find in page match (background-color and color)
	PSEUDO_ELEMENT_SEARCH_TEXT_CURRENT, // ::search-text:current: the match find in page is on
	PSEUDO_ELEMENT_DETAILS_CONTENT, // ::details-content of a <details>: a box around everything but its first <summary> (an empty one when it is closed)
	PSEUDO_ELEMENT_BACKDROP, // ::backdrop of an element in the top layer
	PSEUDO_ELEMENT_PART, // Only inside the selector parser: a part of a form control (see Node::internal); becomes a type selector.
	PSEUDO_ELEMENT_SCROLLBAR, // ::-webkit-scrollbar: the bar itself (its width and height are the bar's thickness)
	PSEUDO_ELEMENT_SCROLLBAR_THUMB,
	PSEUDO_ELEMENT_SCROLLBAR_TRACK,
	PSEUDO_ELEMENT_SCROLLBAR_BUTTON,
	PSEUDO_ELEMENT_SCROLLBAR_CORNER,
	PSEUDO_ELEMENT_COUNT,
};

// The state bits a scrollbar part is matched against (what :hover, :active, :vertical ... mean inside ::-webkit-scrollbar-*).
enum ScrollbarMatchState : uint32_t {
	SB_STATE_HOVER = 1 << 0,
	SB_STATE_ACTIVE = 1 << 1,
	SB_STATE_VERTICAL = 1 << 2,
	SB_STATE_HORIZONTAL = 1 << 3,
	SB_STATE_START = 1 << 4, // a button at the start of the track (the decrement one)
	SB_STATE_END = 1 << 5,
	SB_STATE_NO_BUTTON = 1 << 6,
	SB_STATE_SINGLE_BUTTON = 1 << 7,
	SB_STATE_DOUBLE_BUTTON = 1 << 8,
	SB_STATE_CORNER_PRESENT = 1 << 9,
};
void css_set_scrollbar_match_state(uint32_t p_state);

struct SelectorList;

enum Combinator : uint8_t {
	COMBINATOR_NONE, // First compound (leftmost).
	COMBINATOR_DESCENDANT,
	COMBINATOR_CHILD, // >
	COMBINATOR_NEXT_SIBLING, // +
	COMBINATOR_SUBSEQUENT_SIBLING, // ~
};

// What few simple selectors carry (task 783): the An+B of an :nth-*() and the selector list of :not()/:is()/:where()/:has()/nth-child(of S). A
// simple selector keeps one reference to it, not the fields, so the common ones (a type, a class, an id) stay at 24 bytes. Counted, so a copy of
// a simple selector shares it; it is never changed once a selector is parsed. CssSelectorListHolder (selectors.cpp) is the one that owns a list.
class SelectorExtra : public RefCounted {
public:
	const SelectorList *list_ptr = nullptr; // null: an :nth-*() without "of S"
	int32_t nth_a = 0; // An+B for nth-*.
	int32_t nth_b = 0;
};

struct SimpleSelector {
	SimpleSelectorType type = SEL_UNIVERSAL;
	AttributeOp attr_op = ATTR_EXISTS;
	bool case_insensitive : 1; // (bits, so that has_extra fits in the eight bytes of these fields; both start false, see the constructors)
	bool has_extra : 1; // which of the two the slot below holds: a pseudo-class with a selector list or An+B holds `extra_`, an attribute
	// selector or a pseudo-class with a text (:lang(), :dir(), :-godot-device()) holds `value_`, none of the others hold either
	PseudoClass pseudo = PSEUDO_NONE;
	PseudoElement pseudo_element = PSEUDO_ELEMENT_NONE;
	// Where this simple selector sits in its compound (task 775; set by CompoundArray, never by hand). A selector keeps all its simple
	// selectors in one array; a compound is a run of it, the first of the run carries the combinator to the compound before it.
	Combinator combinator = COMBINATOR_NONE; // the first of a compound
	uint16_t compound_pos = 0; // the first of a compound: COMPOUND_START | how many simple selectors it has; any other: how far back the first is
	StringName name;

private:
	union {
		String value_; // the attribute's value or the pseudo-class's text; empty if has_extra
		Ref<RefCounted> extra_; // a SelectorExtra, if has_extra
	};

	void _copy_payload(const SimpleSelector &p_other) {
		has_extra = p_other.has_extra;
		if (has_extra) {
			::new (&extra_) Ref<RefCounted>(p_other.extra_);
		} else {
			::new (&value_) String(p_other.value_);
		}
	}
	void _destroy_payload() {
		if (has_extra) {
			extra_.~Ref<RefCounted>();
		} else {
			value_.~String();
		}
	}

public:
	SimpleSelector() :
			case_insensitive(false), has_extra(false), value_() {}
	SimpleSelector(const SimpleSelector &p_other) :
			type(p_other.type), attr_op(p_other.attr_op), case_insensitive(p_other.case_insensitive), has_extra(false), pseudo(p_other.pseudo), pseudo_element(p_other.pseudo_element), combinator(p_other.combinator), compound_pos(p_other.compound_pos), name(p_other.name) {
		_copy_payload(p_other);
	}
	SimpleSelector(SimpleSelector &&p_other) :
			type(p_other.type), attr_op(p_other.attr_op), case_insensitive(p_other.case_insensitive), has_extra(false), pseudo(p_other.pseudo), pseudo_element(p_other.pseudo_element), combinator(p_other.combinator), compound_pos(p_other.compound_pos), name(std::move(p_other.name)) {
		has_extra = p_other.has_extra;
		if (has_extra) {
			::new (&extra_) Ref<RefCounted>(std::move(p_other.extra_));
		} else {
			::new (&value_) String(std::move(p_other.value_));
		}
	}
	SimpleSelector &operator=(const SimpleSelector &p_other) {
		if (this != &p_other) {
			_destroy_payload();
			type = p_other.type;
			attr_op = p_other.attr_op;
			case_insensitive = p_other.case_insensitive;
			pseudo = p_other.pseudo;
			pseudo_element = p_other.pseudo_element;
			combinator = p_other.combinator;
			compound_pos = p_other.compound_pos;
			name = p_other.name;
			_copy_payload(p_other);
		}
		return *this;
	}
	SimpleSelector &operator=(SimpleSelector &&p_other) {
		if (this != &p_other) {
			SimpleSelector copy(std::move(p_other));
			_destroy_payload();
			type = copy.type;
			attr_op = copy.attr_op;
			case_insensitive = copy.case_insensitive;
			pseudo = copy.pseudo;
			pseudo_element = copy.pseudo_element;
			combinator = copy.combinator;
			compound_pos = copy.compound_pos;
			name = std::move(copy.name);
			has_extra = copy.has_extra;
			if (has_extra) {
				::new (&extra_) Ref<RefCounted>(std::move(copy.extra_));
			} else {
				::new (&value_) String(std::move(copy.value_));
			}
		}
		return *this;
	}
	~SimpleSelector() { _destroy_payload(); }

	// The attribute's value or the pseudo-class's text ("" for any other).
	const String &value() const {
		static const String empty;
		return has_extra ? empty : value_;
	}
	void set_value(const String &p_value) {
		_destroy_payload();
		has_extra = false;
		::new (&value_) String(p_value);
	}
	// An+B of :nth-*(), 0 for any other.
	int32_t nth_a() const { return has_extra ? static_cast<const SelectorExtra *>(extra_.ptr())->nth_a : 0; }
	int32_t nth_b() const { return has_extra ? static_cast<const SelectorExtra *>(extra_.ptr())->nth_b : 0; }
	// The selector list of :not(), :is(), :where(), :has() and nth-child(of S); null for any other.
	const SelectorList *argument() const { return has_extra ? static_cast<const SelectorExtra *>(extra_.ptr())->list_ptr : nullptr; }
	// Parser and snapshot only, on a simple selector no one else holds yet: a holder whose list is `argument()`, or the An+B.
	void set_extra(const Ref<RefCounted> &p_extra) {
		_destroy_payload();
		has_extra = true;
		::new (&extra_) Ref<RefCounted>(p_extra);
	}
	void set_nth(int32_t p_a, int32_t p_b) {
		if (p_a == 0 && p_b == 0) {
			return;
		}
		if (!has_extra) {
			Ref<SelectorExtra> extra;
			extra.instantiate();
			set_extra(extra);
		}
		SelectorExtra *extra = static_cast<SelectorExtra *>(extra_.ptr());
		extra->nth_a = p_a;
		extra->nth_b = p_b;
	}

	static constexpr uint16_t COMPOUND_START = 0x8000;
	static constexpr int MAX_COMPOUND_SIZE = 0x7fff;
};

// A run of simple selectors, as CompoundArray hands them out: iterates and indexes like a Vector<SimpleSelector>.
struct SimpleSpan {
	const SimpleSelector *data = nullptr;
	int count = 0;
	int size() const { return count; }
	bool is_empty() const { return count == 0; }
	const SimpleSelector &operator[](int p_index) const { return data[p_index]; }
	const SimpleSelector *begin() const { return data; }
	const SimpleSelector *end() const { return data + count; }
};

// One compound of a selector, a value that reads the selector's array (it is not stored anywhere: keep what it points into, not it).
struct CompoundSelector {
	Combinator combinator = COMBINATOR_NONE; // How this compound relates to the one before it (to its left).
	SimpleSpan simple;
};

// A compound while the parser or a loader builds it; CompoundArray::push_back() and take() flatten it. The parser keeps its own on a stack of
// these that is never freed (selectors.cpp), so a selector parsed makes no block of its own for a compound.
struct CompoundBuild {
	Combinator combinator = COMBINATOR_NONE;
	LocalVector<SimpleSelector> simple;
};

// The compounds of a selector, left to right (the last is the subject), kept flat in one Vector<SimpleSelector> (task 775): one block for
// a selector where a Vector of Vectors made one for it and one for every compound, and a match walks one run of memory. A compound is
// named by `start`, the index of its first simple selector; walking left from the subject costs the previous compound's first index
// (prev_start()), right from the first its next one (next_start()).
struct CompoundArray {
	Vector<SimpleSelector> parts;

	// How many compounds: a walk of the runs (a selector has a few), so the struct carries no count.
	int size() const {
		int n = 0;
		for (int start = 0; start < parts.size(); start = next_start(start)) {
			n++;
		}
		return n;
	}
	bool is_empty() const { return parts.is_empty(); }
	// The compound whose first simple selector is parts[p_start].
	CompoundSelector at_start(int p_start) const {
		const SimpleSelector *p = parts.ptr();
		CompoundSelector c;
		c.combinator = p[p_start].combinator;
		c.simple.data = p + p_start;
		c.simple.count = p[p_start].compound_pos & ~SimpleSelector::COMPOUND_START;
		return c;
	}
	int subject_start() const {
		const int last = parts.size() - 1;
		const uint16_t pos = parts.ptr()[last].compound_pos;
		return (pos & SimpleSelector::COMPOUND_START) ? last : last - pos;
	}
	// The first index of the compound before the one starting at p_start; -1 for the first compound.
	int prev_start(int p_start) const {
		if (p_start == 0) {
			return -1;
		}
		const uint16_t pos = parts.ptr()[p_start - 1].compound_pos;
		return (pos & SimpleSelector::COMPOUND_START) ? p_start - 1 : p_start - 1 - pos;
	}
	// The first index of the compound after the one starting at p_start; parts.size() for the subject.
	int next_start(int p_start) const { return p_start + (parts.ptr()[p_start].compound_pos & ~SimpleSelector::COMPOUND_START); }

	// The subject.
	CompoundSelector back() const { return at_start(subject_start()); }

	// By position: a walk from the first (the matcher and the :has() walk use starts instead).
	CompoundSelector operator[](int p_index) const {
		int start = 0;
		for (int i = 0; i < p_index; i++) {
			start = next_start(start);
		}
		return at_start(start);
	}

	// Makes room for p_total simple selectors in one block, so the compounds added after it make no other (what a parser does when it knows the
	// whole selector).
	void reserve_parts(int p_total) { parts.reserve_exact(p_total); }
	// Adds a compound at the end; false when it has no simple selector or more than a run can number.
	bool push_back(const CompoundBuild &p_compound) {
		const int n = p_compound.simple.size();
		if (n == 0 || n > SimpleSelector::MAX_COMPOUND_SIZE) {
			return false;
		}
		if (parts.is_empty()) {
			parts.reserve_exact(n);
		}
		for (int i = 0; i < n; i++) {
			add_part(SimpleSelector(p_compound.simple[i]), i, n, p_compound.combinator);
		}
		return true;
	}
	// The same, moving the simple selectors out of p_compound (it is left empty): what the parser and the snapshot loader have no more use for.
	bool take(CompoundBuild &p_compound) {
		const int n = p_compound.simple.size();
		if (n == 0 || n > SimpleSelector::MAX_COMPOUND_SIZE) {
			return false;
		}
		if (parts.is_empty()) {
			parts.reserve_exact(n);
		}
		for (int i = 0; i < n; i++) {
			add_part(std::move(p_compound.simple[i]), i, n, p_compound.combinator);
		}
		p_compound.simple.clear();
		return true;
	}
	void clear() {
		parts.clear();
	}

	void add_part(SimpleSelector &&p_simple, int p_index, int p_count, Combinator p_combinator) {
		p_simple.combinator = p_index == 0 ? p_combinator : COMBINATOR_NONE;
		p_simple.compound_pos = p_index == 0 ? (uint16_t)(SimpleSelector::COMPOUND_START | p_count) : (uint16_t)p_index;
		parts.push_back(std::move(p_simple));
	}

	struct Iterator {
		const CompoundArray *array;
		int start;
		CompoundSelector operator*() const { return array->at_start(start); }
		Iterator &operator++() {
			start = array->next_start(start);
			return *this;
		}
		bool operator!=(const Iterator &p_other) const { return start != p_other.start; }
	};
	Iterator begin() const { return { this, 0 }; }
	Iterator end() const { return { this, (int)parts.size() }; }
};

struct Selector {
	CompoundArray compounds;
	uint32_t specificity = 0; // (a << 20) | (b << 10) | c, each clamped to 1023.
	PseudoElement pseudo_element = PSEUDO_ELEMENT_NONE;
};

struct SelectorList {
	Vector<Selector> selectors;
	bool scope_root = false; // The `:where(:scope)` a @scope body is nested in: a rule that names :scope is not made relative to it.
};

// ---- Stylesheet AST ----

enum CssRuleType : uint8_t {
	CSS_RULE_STYLE,
	CSS_RULE_MEDIA,
	CSS_RULE_CONTAINER,
	CSS_RULE_SUPPORTS,
	CSS_RULE_KEYFRAMES,
	CSS_RULE_FONT_FACE,
	CSS_RULE_IMPORT,
	CSS_RULE_PROPERTY, // @property
	CSS_RULE_LAYER, // @layer: a block (name = the dotted layer name, empty when anonymous; child_rules) or a statement (layer_names)
	CSS_RULE_SCOPE, // @scope (start) to (end): scope_start / scope_end, child_rules hold one synthetic `:where(:scope)` style rule
	CSS_RULE_STARTING_STYLE, // @starting-style: child_rules apply only to the style an element is first shown with
	CSS_RULE_VIEW_TRANSITION, // @view-transition: declarations (navigation, types)
	CSS_RULE_UNKNOWN_AT, // Kept for round-tripping; ignored by the cascade.
	CSS_RULE_POSITION_TRY, // @position-try --name { insets, margins, sizes, alignment, position-area }
	CSS_RULE_COUNTER_STYLE, // @counter-style name { system, symbols, ... }: declarations; name = the style's name
};

struct CssKeyframe {
	Vector<float> offsets; // 0..1, "from"=0, "to"=1.
	Vector<CssDeclaration> declarations;
	SourceSpan span;
};

// What only an at-rule carries (task 769). A style rule is most of every sheet and holds none of this, so it holds a pointer that is null
// for it: CssRule went from 232 bytes to a fraction of that. Read through CssRule::at() (an empty one for a style rule), write through at_mut().
struct CssAtRuleFields {
	StringName at_name; // "media", "keyframes", ...
	CssTokenList prelude; // Raw prelude tokens (media query list, keyframes name, container query, import url...).
	Vector<int> child_rules; // @media/@container/@supports/@layer/@scope/@starting-style bodies: indices into CssStyleSheetData::rules.
	Vector<String> layer_names; // CSS_RULE_LAYER statement (`@layer a, b.c;`): the dotted names, in order.
	SelectorList scope_start; // CSS_RULE_SCOPE: the scoping root selector; empty without a prelude (the document element).
	SelectorList scope_end; // ... and the scoping limit (`to (...)`).
	String import_layer;
	Vector<CssKeyframe> keyframes; // @keyframes.
	String name; // @keyframes / @container name, @property name, @position-try name, @counter-style name.
	bool has_scope_end = false;
	bool import_has_layer = false; // CSS_RULE_IMPORT with layer or layer(name): the imported sheet goes into a layer (name, "" = anonymous).
};

// The empty fields a style rule reads (CssRule::at()).
const CssAtRuleFields &css_empty_at_rule();

struct CssRule {
	CssRuleType type = CSS_RULE_STYLE;
	SourceSpan span; // Whole rule.
	SourceSpan prelude_span; // Selector text or at-rule prelude.
	SourceSpan block_span; // Between and including the braces.

	// CSS_RULE_STYLE.
	SelectorList selectors;
	Vector<CssDeclaration> declarations;
	Vector<int> nested_rules; // Indices into CssStyleSheetData::rules (CSS nesting, '&').

	// At-rules: the fields of CssAtRuleFields, made on the first write.
	LazyBox<CssAtRuleFields> at_box;
	const CssAtRuleFields &at() const { return at_box.get() ? *at_box.get() : css_empty_at_rule(); }
	CssAtRuleFields &at_mut() { return at_box.make(); }
};

// A rule the parser rejected (an invalid selector, an at-rule that needs a block it has none of, ...): not in `rules`, so the
// cascade never sees it, but the editor still has to know where it was (language service, modules/html_ui/language/).
struct CssDroppedRule {
	SourceSpan span; // Prelude through the end of the block (or the ';' of a statement at-rule).
	SourceSpan prelude_span;
	SourceSpan block_span; // Invalid when the rule had no block.
	bool at_rule = false;
	StringName at_name; // "media", ... for an at-rule.
};

// Numbers every parse of a sheet, and so moves on whenever any sheet was edited (CssStyleSheetData::revision).
inline SafeNumeric<uint64_t> css_sheet_revisions;

// A parsed stylesheet. Top-level rules are listed in `top_level`; every rule (nested included) lives in `rules`.
// The text of the built-in sheet that a CssStyleSheetData::ua_source names (1 the standard one, 2 the quirks one): made when a tool asks.
String css_user_agent_source(bool p_quirks);

struct CssStyleSheetData {
	String source; // Empty for a built-in sheet (ua_source): read the text through get_source().
	// The built-in sheets do not keep their text, which is 340 KB of UTF-32 that only a tool reads (task 693): 1 for the standard sheet, 2
	// for the quirks one. get_source() makes the text from the embedded copy.
	uint8_t ua_source = 0;
	String get_source() const { return ua_source ? css_user_agent_source(ua_source == 2) : source; }
	String source_path; // res:// path, or "" for inline <style>.
	// Parsed once for every sheet with this text (view/css_style_sheet.cpp): the style engine may index it for several views.
	bool shared_text = false;
	Vector<CssRule> rules;
	Vector<int> top_level;
	Vector<String> errors; // "line:col: message", for the editor.
	Vector<int> error_offsets; // Parallel to `errors`: where in `source` (code points) each one was found.
	Vector<CssDroppedRule> dropped_rules; // In source order of their rejection.
	// Which parse this is, numbered from one counter for the whole process (view/css_style_sheet.cpp). The style engine keeps what it
	// worked out about a sheet's rules for every view that links the sheet, and drops it when the number moves. 0: not numbered.
	uint64_t revision = 0;
	// What the sheet was before its last parse (CssStyleSheet::set_source() keeps one generation, with its own `previous` cut): a view that
	// finds the sheet edited compares the two, so it restyles the elements that the rules that differ can reach and no others (task 688).
	// Null for a sheet that was never edited. Read it only when `previous->data.revision` is the revision the view handed to the engine.
	Ref<RefCounted> previous;
};

// The old parse of an edited sheet, held by CssStyleSheetData::previous.
class CssPreviousSheet : public RefCounted {
public:
	CssStyleSheetData *data = nullptr;
	CssPreviousSheet() { data = memnew(CssStyleSheetData); }
	~CssPreviousSheet() { memdelete(data); }
};

enum CascadeOrigin : uint8_t {
	ORIGIN_USER_AGENT,
	ORIGIN_PRESENTATIONAL, // HTML presentational attributes (bgcolor, align, ...): author level, specificity zero, before every author rule.
	ORIGIN_AUTHOR,
	ORIGIN_INLINE, // style="" attribute; also script-set element.style values.
	ORIGIN_ANIMATION,
	ORIGIN_TRANSITION,
};

// ---- Parsing entry points (css/css_parser.cpp) ----

// Fills the 128 one-character Strings of the ASCII delimiters. Index 0 is U+FFFD (a NUL is that in CSS); String::chr(0) would print "Unexpected NUL character".
void css_build_delimiter_strings(String r_chars[128]);
void css_tokenize(const String &p_source, CssTokenList &r_tokens); // Never fails; follows CSS Syntax 3 error recovery.
struct Limits;
// p_limits: the caps to parse under (dom/html_limits.h); null reads them from the project settings.
void css_parse_stylesheet(const String &p_source, CssStyleSheetData &r_sheet, const Limits *p_limits = nullptr);
void css_parse_declaration_list(const String &p_source, Vector<CssDeclaration> &r_declarations); // style="" attribute.
bool css_parse_selector_list(const CssTokenList &p_tokens, SelectorList &r_list); // css/selectors.cpp
bool css_parse_selector_list(const String &p_text, SelectorList &r_list);
bool css_parse_selector_list_cached(const String &p_text, SelectorList &r_list); // the same, for selectors a script asks again and again (view/html_element.cpp)
void css_selector_cache_clear();
// While one of these lives, selectors with more than p_max simple selectors (arguments of :is() and the like counted in) fail to
// parse on this thread, so their rule is dropped. 0 or less: no limit. css_parse_stylesheet() sets it from the project settings.
struct CssSelectorLimitScope {
	int32_t previous;
	explicit CssSelectorLimitScope(int32_t p_max);
	~CssSelectorLimitScope();
};
// Selector matching (css/selectors.cpp). p_scope is the :scope element or INVALID_NODE.
bool css_selector_matches(const Selector &p_selector, const Dom &p_dom, NodeId p_element, NodeId p_scope = INVALID_NODE);
bool css_selector_list_matches(const SelectorList &p_list, const Dom &p_dom, NodeId p_element, NodeId p_scope = INVALID_NODE);
// One attribute selector or pseudo-class of a compound on its own (what the style sharing fingerprint reads).
bool css_simple_selector_matches(const SimpleSelector &p_simple, const Dom &p_dom, NodeId p_element);
// Running count of the sibling combinators matching has walked; the difference over a cascade says it read siblings.
uint32_t css_selector_sibling_combinator_steps();
uint64_t css_selector_cache_parse_count(); // tests: selector lists the script cache had to parse on this thread since it began
// Running count of :has() evaluations (each asks about the element's descendants or following siblings).
uint32_t css_selector_has_evaluations();
// Running count of the elements a :has() looked at as a possible match for one of its compounds (a work counter for the tests; this thread's).
uint64_t css_selector_has_candidate_steps();
// Running count of matches that ran out of their step budget (and so answered false: see MAX_MATCH_STEPS).
uint32_t css_selector_budget_exhaustions();
// While one of these lives, what a :has() works out about the siblings after an element is kept for the elements after it
// (`li:has(~ .hot)` asked of 2,000 rows scans the list once, not once a row), for as long as the document is not changed. The style
// engine makes one around the cascade of an update; a selector asked outside one is answered the plain way.
class CssSelectorPass {
public:
	explicit CssSelectorPass(const Dom &p_dom);
	~CssSelectorPass();
	CssSelectorPass(const CssSelectorPass &) = delete;
	CssSelectorPass &operator=(const CssSelectorPass &) = delete;
};
// For the tests: off, the passes keep nothing (to compare the answers and the work with the plain way).
void css_selector_pass_set_enabled(bool p_enabled);
// Whether a :has() relative selector (list) matches with p_anchor as the element it is asked of. For the tests.
bool css_has_relative_matches(const SelectorList &p_list, const Dom &p_dom, NodeId p_anchor, NodeId p_scope = INVALID_NODE);

} // namespace HtmlUI
