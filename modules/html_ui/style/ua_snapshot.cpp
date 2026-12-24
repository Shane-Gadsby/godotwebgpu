/**************************************************************************/
/*  ua_snapshot.cpp                                                       */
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

#include "ua_snapshot.h"

#include "../css/selector_parser.h"

#include <type_traits>
#include <utility>

namespace HtmlUI {

// (named, not anonymous: a unity build puts this file in one translation unit with its neighbours, whose names must not meet these)
namespace ua_snapshot_detail {

typedef StyleEngine::Impl Impl;
typedef UaSnapshot::Index Index;

constexpr uint32_t MAGIC = 0x31534155; // "UAS1"
constexpr uint32_t NO_ORDINAL = 0xFFFFFFFFu;
constexpr uint32_t QUIRK_LINK_ORDINAL = 0xFFFFFFFEu; // the static `:link` leaf of quirks mode (Impl::quirk_link_simple())

// The strings of a snapshot, each once: a table at its front. Writing builds it as the data goes by; reading cuts it up once and makes
// each String (and StringName) the first time something asks for it, so a snapshot that is only read in part pays for that part.
struct Pool {
	// Writing.
	HashMap<String, uint32_t> ids;
	Vector<String> order;
	// Reading.
	const uint8_t *base = nullptr;
	LocalVector<uint32_t> offsets;
	LocalVector<uint32_t> lengths;
	LocalVector<String> strings;
	LocalVector<StringName> names;
	LocalVector<uint8_t> made; // bit 0: strings[i] is made, bit 1: names[i] is

	explicit Pool(bool p_writing) {
		if (p_writing) {
			intern(String()); // 0 is the empty string
		}
	}

	uint32_t intern(const String &p_s) {
		const uint32_t *known = ids.getptr(p_s);
		if (known) {
			return *known;
		}
		const uint32_t id = order.size();
		ids[p_s] = id;
		order.push_back(p_s);
		return id;
	}

	// Reads the table at p_begin (the count, then each string as its length and bytes). Returns the position after it, or null.
	const uint8_t *read_table(const uint8_t *p_begin, const uint8_t *p_end) {
		base = p_begin;
		const uint8_t *p = p_begin;
		uint32_t n = 0, shift = 0;
		while (true) {
			if (p >= p_end || shift > 28) {
				return nullptr;
			}
			const uint8_t b = *p++;
			n |= (uint32_t)(b & 0x7f) << shift;
			if (!(b & 0x80)) {
				break;
			}
			shift += 7;
		}
		if (n == 0 || n > (uint32_t)(p_end - p)) {
			return nullptr;
		}
		offsets.resize(n);
		lengths.resize(n);
		strings.resize(n);
		names.resize(n);
		made.resize(n);
		for (uint32_t i = 0; i < n; i++) {
			uint32_t len = 0;
			shift = 0;
			while (true) {
				if (p >= p_end || shift > 28) {
					return nullptr;
				}
				const uint8_t b = *p++;
				len |= (uint32_t)(b & 0x7f) << shift;
				if (!(b & 0x80)) {
					break;
				}
				shift += 7;
			}
			if (len > (uint32_t)(p_end - p)) {
				return nullptr;
			}
			offsets[i] = p - p_begin;
			lengths[i] = len;
			made[i] = 0;
			p += len;
		}
		return p;
	}

	const String &get(uint32_t p_id) {
		if (!(made[p_id] & 1)) {
			strings[p_id] = lengths[p_id] == 0 ? String() : String::utf8((const char *)base + offsets[p_id], lengths[p_id]);
			made[p_id] |= 1;
		}
		return strings[p_id];
	}

	const StringName &get_name(uint32_t p_id) {
		if (!(made[p_id] & 2)) {
			names[p_id] = lengths[p_id] == 0 ? StringName() : StringName(get(p_id));
			made[p_id] |= 2;
		}
		return names[p_id];
	}
};

// One direction of the format. Every structure has one function that reads and writes it, so the two cannot differ: W writes what
// the references hold, !W sets them.
template <bool W>
struct Ar {
	Pool &pool;
	LocalVector<uint8_t> out; // W
	const uint8_t *p = nullptr; // !W
	const uint8_t *end = nullptr;
	bool ok = true;
	int depth = 0; // selector lists inside selector lists: a damaged snapshot must not recurse without end

	explicit Ar(Pool &p_pool) :
			pool(p_pool) {}

	size_t remaining() const { return end - p; }

	void uvar(uint32_t &v) {
		if constexpr (W) {
			uint32_t x = v;
			while (x >= 0x80) {
				out.push_back((uint8_t)(x | 0x80));
				x >>= 7;
			}
			out.push_back((uint8_t)x);
		} else {
			uint32_t x = 0, shift = 0;
			while (true) {
				if (p >= end || shift > 28) {
					ok = false;
					v = 0;
					return;
				}
				const uint8_t b = *p++;
				x |= (uint32_t)(b & 0x7f) << shift;
				if (!(b & 0x80)) {
					break;
				}
				shift += 7;
			}
			v = x;
		}
	}
	void svar(int32_t &v) {
		uint32_t z = W ? (((uint32_t)v << 1) ^ (uint32_t)(v >> 31)) : 0;
		uvar(z);
		if constexpr (!W) {
			v = (int32_t)(z >> 1) ^ -(int32_t)(z & 1);
		}
	}
	void fixed32(uint32_t &v) {
		if constexpr (W) {
			for (int i = 0; i < 4; i++) {
				out.push_back((uint8_t)(v >> (8 * i)));
			}
		} else {
			if (remaining() < 4) {
				ok = false;
				v = 0;
				return;
			}
			v = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
			p += 4;
		}
	}
	void u8(uint8_t &v) {
		if constexpr (W) {
			out.push_back(v);
		} else {
			if (p >= end) {
				ok = false;
				v = 0;
				return;
			}
			v = *p++;
		}
	}
	void flag(bool &v) {
		uint8_t x = v ? 1 : 0;
		u8(x);
		if constexpr (!W) {
			v = x != 0;
		}
	}
	template <class E>
	void en(E &v) {
		uint32_t x = W ? (uint32_t)v : 0;
		uvar(x);
		if constexpr (!W) {
			v = (E)x;
		}
	}
	void i32(int32_t &v) { svar(v); }
	void u32(uint32_t &v) { uvar(v); }
	void f64(double &v) {
		uint8_t kind = 0;
		if constexpr (W) {
			uint64_t bits;
			memcpy(&bits, &v, 8);
			if (bits == 0) {
				kind = 0;
			} else if (v == (double)(int32_t)v && !(v == 0.0)) {
				kind = 1;
			} else {
				kind = 2;
			}
		}
		u8(kind);
		if (kind == 0) {
			if constexpr (!W) {
				v = 0.0;
			}
		} else if (kind == 1) {
			int32_t x = W ? (int32_t)v : 0;
			svar(x);
			if constexpr (!W) {
				v = x;
			}
		} else {
			uint32_t lo = 0, hi = 0;
			if constexpr (W) {
				uint64_t bits;
				memcpy(&bits, &v, 8);
				lo = (uint32_t)bits;
				hi = (uint32_t)(bits >> 32);
			}
			fixed32(lo);
			fixed32(hi);
			if constexpr (!W) {
				const uint64_t bits = ((uint64_t)hi << 32) | lo;
				memcpy(&v, &bits, 8);
			}
		}
	}
	void str(String &v) {
		uint32_t id = W ? pool.intern(v) : 0;
		uvar(id);
		if constexpr (!W) {
			if (id >= pool.strings.size()) {
				ok = false;
				return;
			}
			v = pool.get(id);
		}
	}
	void name(StringName &v) {
		uint32_t id = W ? pool.intern(String(v)) : 0;
		uvar(id);
		if constexpr (!W) {
			if (id >= pool.strings.size()) {
				ok = false;
				return;
			}
			v = pool.get_name(id);
		}
	}
	void span(SourceSpan &s) {
		uint32_t b = W ? (uint32_t)(s.begin + 1) : 0;
		int32_t len = W ? s.end - s.begin : 0;
		uvar(b);
		svar(len);
		if constexpr (!W) {
			s.begin = (int32_t)b - 1;
			s.end = s.begin + len;
		}
	}
};

template <class V>
auto &elem(V &v, uint32_t i) {
	typedef std::remove_const_t<std::remove_reference_t<decltype(std::as_const(v)[i])>> T;
	return const_cast<T &>(std::as_const(v)[i]);
}

// A vector: its length, then each element through p_fn. Reading sizes it first, so the elements stay where they are made.
template <bool W, class V, class F>
void vec(Ar<W> &ar, V &v, F p_fn) {
	uint32_t n = W ? (uint32_t)v.size() : 0;
	ar.uvar(n);
	if constexpr (!W) {
		if (!ar.ok || n > ar.remaining()) {
			ar.ok = false;
			return;
		}
		v.resize(n);
	}
	for (uint32_t i = 0; i < n && ar.ok; i++) {
		p_fn(elem(v, i));
	}
}

template <bool W, class V>
void int_vec(Ar<W> &ar, V &v) {
	vec(ar, v, [&](int &x) {
		int32_t y = x;
		ar.i32(y);
		x = y;
	});
}

// ---- The sheet ----

// A token: its type and flags in one byte, its number (rarely not zero), its text and its place, which is told from where the token before
// it ended (tokens follow each other).
template <bool W>
void ser_token(Ar<W> &ar, CssToken &t, int32_t &r_previous_end) {
	uint8_t head = W ? (uint8_t)(t.type | (t.number_is_integer ? 0x40 : 0) | (t.hash_is_id ? 0x80 : 0)) : 0;
	ar.u8(head);
	if constexpr (!W) {
		t.type = (CssTokenType)(head & 0x3f);
		t.number_is_integer = head & 0x40;
		t.hash_is_id = head & 0x80;
	}
	ar.f64(t.number);
	ar.str(t.value);
	int32_t gap = W ? t.span.begin - r_previous_end : 0;
	int32_t len = W ? t.span.end - t.span.begin : 0;
	ar.svar(gap);
	ar.svar(len);
	if constexpr (!W) {
		t.span.begin = r_previous_end + gap;
		t.span.end = t.span.begin + len;
	}
	r_previous_end = t.span.end;
}

template <bool W>
void ser_tokens(Ar<W> &ar, CssTokenList &l) {
	int32_t previous_end = 0;
	vec(ar, l, [&](CssToken &t) { ser_token(ar, t, previous_end); });
}

bool tokens_equal(const CssTokenList &p_a, const CssTokenList &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (int i = 0; i < p_a.size(); i++) {
		const CssToken &a = p_a[i];
		const CssToken &b = p_b[i];
		if (a.type != b.type || a.number_is_integer != b.number_is_integer || a.hash_is_id != b.hash_is_id || memcmp(&a.number, &b.number, sizeof(double)) != 0 || a.value != b.value || a.span.begin != b.span.begin || a.span.end != b.span.end) {
			return false;
		}
	}
	return true;
}

template <bool W>
void ser_selector_list(Ar<W> &ar, SelectorList &l);

template <bool W>
void ser_simple(Ar<W> &ar, SimpleSelector &s) {
	ar.en(s.type);
	ar.en(s.attr_op);
	bool case_insensitive = s.case_insensitive;
	ar.flag(case_insensitive);
	s.case_insensitive = case_insensitive;
	ar.en(s.pseudo);
	ar.en(s.pseudo_element);
	ar.name(s.name);
	String value = W ? s.value() : String();
	ar.str(value);
	int32_t nth_a = W ? s.nth_a() : 0;
	int32_t nth_b = W ? s.nth_b() : 0;
	ar.i32(nth_a);
	ar.i32(nth_b);
	bool has_argument = W && s.argument();
	ar.flag(has_argument);
	if (has_argument) {
		if (ar.depth >= 16) {
			ar.ok = false;
			return;
		}
		ar.depth++;
		struct Leave {
			int &depth;
			~Leave() { depth--; }
		} leave{ ar.depth };
		if constexpr (W) {
			ser_selector_list(ar, const_cast<SelectorList &>(*s.argument()));
		} else {
			SelectorList *list = nullptr;
			s.set_extra(css_new_selector_list_holder(list));
			ser_selector_list(ar, *list);
		}
	}
	if constexpr (!W) {
		if (!value.is_empty()) {
			if (s.has_extra) {
				ar.ok = false; // a value and a selector list in one simple selector: the parser makes none
				return;
			}
			s.set_value(value);
		}
		s.set_nth(nth_a, nth_b);
	}
}

template <bool W>
void ser_selector(Ar<W> &ar, Selector &s) {
	// The compounds of a selector are flat in memory (task 775); the bytes are as they were: the number of compounds, then for each its
	// combinator and its simple selectors.
	uint32_t n = W ? (uint32_t)s.compounds.size() : 0;
	ar.uvar(n);
	if constexpr (W) {
		int start = 0;
		for (uint32_t i = 0; i < n && ar.ok; i++) {
			const CompoundSelector c = s.compounds.at_start(start);
			ar.en(c.combinator);
			uint32_t len = (uint32_t)c.simple.size();
			ar.uvar(len);
			for (int k = 0; k < c.simple.size() && ar.ok; k++) {
				ser_simple(ar, const_cast<SimpleSelector &>(c.simple[k]));
			}
			start = s.compounds.next_start(start);
		}
	} else {
		if (!ar.ok || n > ar.remaining()) {
			ar.ok = false;
			return;
		}
		s.compounds.clear();
		for (uint32_t i = 0; i < n && ar.ok; i++) {
			CompoundBuild c;
			ar.en(c.combinator);
			uint32_t len = 0;
			ar.uvar(len);
			if (!ar.ok || len > ar.remaining()) {
				ar.ok = false;
				return;
			}
			c.simple.resize(len);
			for (uint32_t k = 0; k < len && ar.ok; k++) {
				ser_simple(ar, c.simple[k]);
			}
			if (ar.ok && !s.compounds.take(c)) {
				ar.ok = false;
			}
		}
	}
	ar.u32(s.specificity);
	ar.en(s.pseudo_element);
}

template <bool W>
void ser_selector_list(Ar<W> &ar, SelectorList &l) {
	vec(ar, l.selectors, [&](Selector &s) { ser_selector(ar, s); });
	ar.flag(l.scope_root);
}

template <bool W>
void ser_declaration(Ar<W> &ar, CssDeclaration &d) {
	ar.name(d.name);
	ser_tokens(ar, d.value);
	ar.flag(d.important);
	ar.span(d.span);
	ar.span(d.value_span);
}

// A rule with nothing but the parts of a style rule is written in a short form; any other rule (the sheet has one @starting-style
// block and its rules) carries every field.
template <bool W>
void ser_rule(Ar<W> &ar, CssRule &r) {
	bool plain = false;
	if constexpr (W) {
		const CssAtRuleFields &c = r.at();
		plain = r.type == CSS_RULE_STYLE && r.nested_rules.is_empty() && c.at_name == StringName() && c.prelude.is_empty() && c.child_rules.is_empty() && c.layer_names.is_empty() && c.scope_start.selectors.is_empty() && c.scope_end.selectors.is_empty() && !c.scope_start.scope_root && !c.scope_end.scope_root && !c.has_scope_end && !c.import_has_layer && c.import_layer.is_empty() && c.keyframes.is_empty() && c.name.is_empty();
	}
	ar.flag(plain);
	ar.en(r.type);
	ar.span(r.span);
	ar.span(r.prelude_span);
	ar.span(r.block_span);
	ser_selector_list(ar, r.selectors);
	vec(ar, r.declarations, [&](CssDeclaration &d) { ser_declaration(ar, d); });
	if (plain) {
		return;
	}
	int_vec(ar, r.nested_rules);
	CssAtRuleFields &a = r.at_mut();
	ar.name(a.at_name);
	ser_tokens(ar, a.prelude);
	int_vec(ar, a.child_rules);
	vec(ar, a.layer_names, [&](String &s) { ar.str(s); });
	ser_selector_list(ar, a.scope_start);
	ser_selector_list(ar, a.scope_end);
	ar.flag(a.has_scope_end);
	ar.flag(a.import_has_layer);
	ar.str(a.import_layer);
	vec(ar, a.keyframes, [&](CssKeyframe &k) {
		vec(ar, k.offsets, [&](float &f) {
			uint32_t bits = 0;
			if constexpr (W) {
				memcpy(&bits, &f, 4);
			}
			ar.fixed32(bits);
			if constexpr (!W) {
				memcpy(&f, &bits, 4);
			}
		});
		vec(ar, k.declarations, [&](CssDeclaration &d) { ser_declaration(ar, d); });
		ar.span(k.span);
	});
	ar.str(a.name);
}

template <bool W>
void ser_sheet(Ar<W> &ar, CssStyleSheetData &s) {
	vec(ar, s.rules, [&](CssRule &r) { ser_rule(ar, r); });
	int_vec(ar, s.top_level);
	vec(ar, s.errors, [&](String &e) { ar.str(e); });
	int_vec(ar, s.error_offsets);
	vec(ar, s.dropped_rules, [&](CssDroppedRule &d) {
		ar.span(d.span);
		ar.span(d.prelude_span);
		ar.span(d.block_span);
		ar.flag(d.at_rule);
		ar.name(d.at_name);
	});
}

// ---- What the index points at ----

// Every Selector and SimpleSelector of the sheets in one fixed order (a selector, then each of its simple selectors, each followed by
// the selectors of its argument), so a pointer into a sheet is written as its place in that order and found again in the sheet that
// was read.
struct Pointers {
	LocalVector<const Selector *> selectors;
	LocalVector<const SimpleSelector *> simples;
	HashMap<const Selector *, uint32_t> selector_ids;
	HashMap<const SimpleSelector *, uint32_t> simple_ids;
	bool map = false;

	void add(const Selector &s) {
		if (map) {
			selector_ids[&s] = selectors.size();
		}
		selectors.push_back(&s);
		for (const CompoundSelector &c : s.compounds) {
			for (const SimpleSelector &ss : c.simple) {
				if (map) {
					simple_ids[&ss] = simples.size();
				}
				simples.push_back(&ss);
				if (ss.argument()) {
					add(*ss.argument());
				}
			}
		}
	}
	void add(const SelectorList &l) {
		for (const Selector &s : l.selectors) {
			add(s);
		}
	}
	void add(const CssStyleSheetData &p_sheet) {
		for (const CssRule &r : p_sheet.rules) {
			add(r.selectors);
			add(r.at().scope_start);
			add(r.at().scope_end);
		}
	}
};

// ---- The index ----

// What an index needs from the format besides the bytes: the sheets its rules came from and where their selectors are.
struct IndexContext {
	const CssStyleSheetData *sheets[2] = { nullptr, nullptr };
	const Pointers *pointers = nullptr;
};

// An expanded declaration. A longhand's value is the source declaration's, which is then not written again.
template <bool W>
void ser_expanded(Ar<W> &ar, ExpandedDecl &e, const CssRule *p_rule) {
	ar.en(e.prop);
	uint8_t flags = W ? (e.important ? 1 : 0) | (e.has_var ? 2 : 0) | (e.revert_layer ? 4 : 0) | (e.uses_cq ? 8 : 0) : 0;
	ar.u8(flags);
	if constexpr (W) {
		if (e.base_path) {
			ar.ok = false; // the built-in sheets resolve no url() against anything
		}
	} else {
		e.important = flags & 1;
		e.has_var = flags & 2;
		e.revert_layer = flags & 4;
		e.uses_cq = flags & 8;
	}
	ar.name(e.custom);
	ar.i32(e.decl_index);
	const CssDeclaration *source = (p_rule && e.decl_index >= 0 && e.decl_index < p_rule->declarations.size()) ? &p_rule->declarations[e.decl_index] : nullptr;
	bool same = W && source && tokens_equal(e.value, source->value);
	ar.flag(same);
	if (same) {
		if (!source) {
			ar.ok = false;
			return;
		}
		if constexpr (!W) {
			e.value = source->value;
		}
	} else {
		ser_tokens(ar, e.value);
	}
	ar.u32(e.seq);
}

template <bool W>
void ser_decl_set(Ar<W> &ar, DeclSet &d, const IndexContext &c) {
	uint32_t sheet_id = 2;
	if constexpr (W) {
		sheet_id = d.sheet == c.sheets[0] ? 0 : (d.sheet == c.sheets[1] ? 1 : 2);
	}
	ar.uvar(sheet_id);
	if (sheet_id > 1 || !c.sheets[sheet_id]) {
		ar.ok = false; // a rule of some other sheet: not an index of the built-in sheets
		return;
	}
	d.sheet = c.sheets[sheet_id];
	ar.i32(d.rule_index);
	ar.en(d.origin);
	const CssRule *rule = (d.rule_index >= 0 && d.rule_index < d.sheet->rules.size()) ? &d.sheet->rules[d.rule_index] : nullptr;
	vec(ar, d.decls, [&](ExpandedDecl &e) { ser_expanded(ar, e, rule); });
	int_vec(ar, d.container_conds);
	ar.i32(d.layer);
	int_vec(ar, d.scope_conds);
	ar.flag(d.starting);
}

template <bool W>
void ser_indexed_selector(Ar<W> &ar, IndexedSelector &s, const IndexContext &c) {
	uint32_t ordinal = NO_ORDINAL;
	if constexpr (W) {
		if (s.selector) {
			const uint32_t *id = c.pointers->selector_ids.getptr(s.selector);
			if (!id) {
				ar.ok = false;
				return;
			}
			ordinal = *id;
		}
	}
	ar.u32(ordinal);
	if constexpr (!W) {
		if (ordinal == NO_ORDINAL) {
			s.selector = nullptr;
		} else if (ordinal < c.pointers->selectors.size()) {
			s.selector = c.pointers->selectors[ordinal];
		} else {
			ar.ok = false;
			return;
		}
	}
	ar.i32(s.set);
	ar.u32(s.specificity);
	ar.en(s.pseudo);
	ar.u8(s.hash_count);
	if (s.hash_count > 4) {
		ar.ok = false;
		return;
	}
	for (int i = 0; i < 4; i++) {
		if (i < s.hash_count) {
			ar.fixed32(s.hashes[i]);
		} else if constexpr (!W) {
			s.hashes[i] = 0;
		}
	}
	ar.u8(s.native_mask);
}

template <bool W, class K, class V, class F>
void map(Ar<W> &ar, HashMap<K, V> &m, F p_fn) {
	uint32_t n = W ? (uint32_t)m.size() : 0;
	ar.uvar(n);
	if constexpr (W) {
		for (auto &kv : m) {
			K k = kv.key;
			p_fn(k, const_cast<V &>(kv.value));
		}
	} else {
		if (n > ar.remaining()) {
			ar.ok = false;
			return;
		}
		for (uint32_t i = 0; i < n && ar.ok; i++) {
			K k;
			V v;
			p_fn(k, v);
			m.insert(k, v);
		}
	}
}

template <bool W>
void ser_name_set(Ar<W> &ar, HashSet<StringName> &s) {
	uint32_t n = W ? (uint32_t)s.size() : 0;
	ar.uvar(n);
	if constexpr (W) {
		for (const StringName &x : s) {
			StringName y = x;
			ar.name(y);
		}
	} else {
		if (n > ar.remaining()) {
			ar.ok = false;
			return;
		}
		for (uint32_t i = 0; i < n && ar.ok; i++) {
			StringName y;
			ar.name(y);
			s.insert(y);
		}
	}
}

// A vector whose first elements may be those of p_base's (the quirks index registers the standard sheet's rules first, in the same order,
// then its own: the same sets and selectors again): how many are the base's, then the others. Elements are told apart by what they write.
template <bool W, class V, class F>
void prefixed_vec(Ar<W> &ar, V &v, const V *p_base, F p_fn) {
	uint32_t shared = 0;
	if constexpr (W) {
		if (p_base) {
			const uint32_t limit = MIN(v.size(), p_base->size());
			while (shared < limit) {
				Ar<true> a(ar.pool), b(ar.pool);
				p_fn(a, elem(v, shared));
				p_fn(b, elem(*const_cast<V *>(p_base), shared));
				if (!a.ok || !b.ok || a.out.size() != b.out.size() || memcmp(a.out.ptr(), b.out.ptr(), a.out.size()) != 0) {
					break;
				}
				shared++;
			}
		}
	}
	ar.uvar(shared);
	if constexpr (!W) {
		if (shared > 0 && (!p_base || shared > p_base->size())) {
			ar.ok = false;
			return;
		}
		v.clear();
		for (uint32_t i = 0; i < shared; i++) {
			v.push_back((*p_base)[i]);
		}
	}
	uint32_t n = W ? (uint32_t)v.size() - shared : 0;
	ar.uvar(n);
	if constexpr (!W) {
		if (!ar.ok || n > ar.remaining()) {
			ar.ok = false;
			return;
		}
		v.resize(shared + n);
	}
	for (uint32_t i = shared; i < shared + n && ar.ok; i++) {
		p_fn(ar, elem(v, i));
	}
}

template <bool W>
void ser_rule_index(Ar<W> &ar, Impl::RuleIndex &r, const IndexContext &c, const Impl::RuleIndex *p_base) {
	auto set_fn = [&](auto &a, DeclSet &d) { ser_decl_set(a, d, c); };
	auto selector_fn = [&](auto &a, IndexedSelector &s) { ser_indexed_selector(a, s, c); };
	prefixed_vec(ar, r.sets, p_base ? &p_base->sets : nullptr, set_fn);
	prefixed_vec(ar, r.selectors, p_base ? &p_base->selectors : nullptr, selector_fn);
	prefixed_vec(ar, r.empty_sets, p_base ? &p_base->empty_sets : nullptr, set_fn);
	prefixed_vec(ar, r.empty_selectors, p_base ? &p_base->empty_selectors : nullptr, selector_fn);
	for (HashMap<StringName, LocalVector<int>> *m : { &r.by_id, &r.by_class, &r.by_tag }) {
		map(ar, *m, [&](StringName &k, LocalVector<int> &v) {
			ar.name(k);
			int_vec(ar, v);
		});
	}
	int_vec(ar, r.universal);
	for (int i = 0; i < PSEUDO_ELEMENT_COUNT; i++) {
		int_vec(ar, r.pseudo_selectors[i]);
	}
}

template <bool W>
void ser_index(Ar<W> &ar, Index &u, const IndexContext &c, const Index *p_base) {
	ser_rule_index(ar, u.rules, c, p_base ? &p_base->rules : nullptr);
	for (int i = 0; i < PSEUDO_ELEMENT_COUNT; i++) {
		ar.flag(u.has_pseudo_rules[i]);
	}
	ar.flag(u.has_ancestor_deps);
	ar.flag(u.has_structural_from_end);
	ar.flag(u.has_structural_nonsubject);
	{
		uint32_t n = 0;
		if constexpr (W) {
			for (int i = 0; i < CSS_PROP_COUNT; i++) {
				n += u.important_props[i] ? 1 : 0;
			}
		}
		ar.uvar(n);
		if constexpr (W) {
			for (uint32_t i = 0; i < CSS_PROP_COUNT; i++) {
				if (u.important_props[i]) {
					uint32_t x = i;
					ar.uvar(x);
				}
			}
		} else {
			for (uint32_t i = 0; i < n && ar.ok; i++) {
				uint32_t x = 0;
				ar.uvar(x);
				if (x >= CSS_PROP_COUNT) {
					ar.ok = false;
					return;
				}
				u.important_props[x] = true;
			}
		}
	}
	ar.flag(u.important_logical);
	ar.flag(u.has_inherit_keyword);
	ar.u8(u.inherit_known);
	ar.flag(u.has_attr_function);
	ar.flag(u.has_starting_rules);
	ar.flag(u.has_cq_units);
	ar.flag(u.custom_cq);
	ar.u32(u.next_seq);
	ar.flag(u.fp_ok);
	ser_name_set(ar, u.fp_classes);
	ser_name_set(ar, u.fp_ids);
	ar.u32(u.fp_state_mask);
	vec(ar, u.fp_leaves, [&](Impl::FpLeaf &l) {
		uint32_t ordinal = NO_ORDINAL;
		if constexpr (W) {
			if (l.simple == &Impl::quirk_link_simple()) {
				ordinal = QUIRK_LINK_ORDINAL;
			} else {
				const uint32_t *id = c.pointers->simple_ids.getptr(l.simple);
				if (!id) {
					ar.ok = false;
					return;
				}
				ordinal = *id;
			}
		}
		ar.u32(ordinal);
		if constexpr (!W) {
			if (ordinal == QUIRK_LINK_ORDINAL) {
				l.simple = &Impl::quirk_link_simple();
			} else if (ordinal < c.pointers->simples.size()) {
				l.simple = c.pointers->simples[ordinal];
			} else {
				ar.ok = false;
				return;
			}
		}
		ar.name(l.tag);
		ar.name(l.id);
		vec(ar, l.classes, [&](StringName &n) { ar.name(n); });
	});
	if constexpr (!W) {
		// (the keys look a leaf up by what it is, and one holds the address of its selector's argument: made again, not read)
		for (uint32_t i = 0; ar.ok && i < u.fp_leaves.size(); i++) {
			u.fp_leaf_index[Impl::fp_leaf_key(*u.fp_leaves[i].simple, u.fp_leaves[i])] = i;
		}
	}
	for (HashMap<StringName, LocalVector<int>> *m : { &u.fp_leaves_by_tag, &u.fp_leaves_by_attribute }) {
		map(ar, *m, [&](StringName &k, LocalVector<int> &v) {
			ar.name(k);
			int_vec(ar, v);
		});
	}
	int_vec(ar, u.fp_leaves_any);
	for (HashMap<StringName, uint8_t> *m : { &u.inv_class, &u.inv_id, &u.inv_attr }) {
		map(ar, *m, [&](StringName &k, uint8_t &v) {
			ar.name(k);
			ar.u8(v);
		});
	}
	ar.u8(u.inv_class_any);
	ar.u8(u.inv_id_any);
	ar.u8(u.inv_attr_any);
	ar.u8(u.inv_class_union);
	ar.u8(u.inv_id_union);
	ar.u32(u.inv_state_descendants);
	ar.u32(u.inv_state_siblings);
	prefixed_vec(ar, u.state_sets, p_base ? &p_base->state_sets : nullptr, [&](auto &a, Impl::StateInvalidationSet &s) {
		a.u32(s.bits);
		a.u8(s.flags);
		a.flag(s.compound_empty);
		a.en(s.key_type);
		a.name(s.key_name);
		ser_selector(a, s.compound);
	});
	vec(ar, u.has_entries, [&](Impl::HasEntry &h) {
		ar.u8(h.flags);
		ar.flag(h.wide);
		ar.flag(h.sibling_args);
		ar.en(h.key_type);
		ar.name(h.key_name);
		vec(ar, h.relatives, [&](Impl::HasRelative &r) {
			vec(ar, r.compounds, [&](Impl::HasCompound &hc) {
				ser_name_set(ar, hc.classes);
				ser_name_set(ar, hc.ids);
				ser_name_set(ar, hc.attrs);
				ar.u32(hc.state_bits);
				ar.flag(hc.any_class);
				ar.flag(hc.any_id);
				ar.flag(hc.any_attr);
				ar.flag(hc.wide);
				ar.u8(hc.combinator);
			});
		});
	});
	ar.flag(u.has_has_selectors);
}

// ---- The file ----

// The numbers the layout of the bytes depends on besides the sheets: a snapshot made when one of them was another value is not read.
void schema(uint32_t (&r_words)[3]) {
	r_words[0] = CSS_PROP_COUNT;
	r_words[1] = PSEUDO_ELEMENT_COUNT;
	r_words[2] = 256; // (the cap on fingerprint leaves there was: kept so a snapshot made with it still reads)
}

void put32(LocalVector<uint8_t> &r_out, uint32_t v) {
	for (int i = 0; i < 4; i++) {
		r_out.push_back((uint8_t)(v >> (8 * i)));
	}
}

uint32_t get32(const uint8_t *p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

// The head of a snapshot: the stamp, the magic, the schema, then the lengths of the string table, the standard section and the
// quirks section. Returns the three sections, or false when the bytes are not for this engine and these sheets.
struct Sections {
	const uint8_t *strings = nullptr, *strings_end = nullptr;
	const uint8_t *standard = nullptr, *standard_end = nullptr;
	const uint8_t *quirks = nullptr, *quirks_end = nullptr;
};

constexpr int HEAD_SIZE = UaSnapshot::STAMP_SIZE + 4 + 12 + 12;

bool open_sections(const uint8_t *p_data, size_t p_size, const uint8_t *p_stamp, Sections &r_sections) {
	if (!p_data || p_size < (size_t)HEAD_SIZE || memcmp(p_data, p_stamp, UaSnapshot::STAMP_SIZE) != 0) {
		return false;
	}
	const uint8_t *p = p_data + UaSnapshot::STAMP_SIZE;
	if (get32(p) != MAGIC) {
		return false;
	}
	uint32_t words[3];
	schema(words);
	for (int i = 0; i < 3; i++) {
		if (get32(p + 4 + 4 * i) != words[i]) {
			return false;
		}
	}
	const uint32_t lens[3] = { get32(p + 16), get32(p + 20), get32(p + 24) };
	const uint8_t *s = p_data + HEAD_SIZE;
	const size_t left = p_size - HEAD_SIZE;
	if ((uint64_t)lens[0] + lens[1] + lens[2] != left) {
		return false;
	}
	r_sections.strings = s;
	r_sections.strings_end = s + lens[0];
	r_sections.standard = r_sections.strings_end;
	r_sections.standard_end = r_sections.standard + lens[1];
	r_sections.quirks = r_sections.standard_end;
	r_sections.quirks_end = r_sections.quirks + lens[2];
	return true;
}

} // namespace ua_snapshot_detail

using namespace ua_snapshot_detail;

void UaSnapshot::write(const CssStyleSheetData &p_sheet, const CssStyleSheetData &p_quirks_sheet, const Index &p_index, const Index &p_quirks_index, const uint8_t *p_stamp, Vector<uint8_t> &r_out) {
	Pool pool(true);
	Pointers pointers;
	pointers.map = true;
	pointers.add(p_sheet);
	pointers.add(p_quirks_sheet);
	IndexContext context;
	context.sheets[0] = &p_sheet;
	context.sheets[1] = &p_quirks_sheet;
	context.pointers = &pointers;

	Ar<true> standard(pool);
	ser_sheet(standard, const_cast<CssStyleSheetData &>(p_sheet));
	ser_index(standard, const_cast<Index &>(p_index), context, nullptr);
	Ar<true> quirks(pool);
	ser_sheet(quirks, const_cast<CssStyleSheetData &>(p_quirks_sheet));
	ser_index(quirks, const_cast<Index &>(p_quirks_index), context, &p_index);
	ERR_FAIL_COND_MSG(!standard.ok || !quirks.ok, "The user-agent snapshot cannot hold these sheets.");

	LocalVector<uint8_t> table;
	{
		Ar<true> t(pool);
		uint32_t n = pool.order.size();
		t.uvar(n);
		for (uint32_t i = 0; i < n; i++) {
			const CharString utf8 = pool.order[i].utf8();
			uint32_t len = utf8.length();
			t.uvar(len);
			for (uint32_t k = 0; k < len; k++) {
				t.out.push_back((uint8_t)utf8[k]);
			}
		}
		table = t.out;
	}

	LocalVector<uint8_t> bytes;
	for (int i = 0; i < STAMP_SIZE; i++) {
		bytes.push_back(p_stamp[i]);
	}
	put32(bytes, MAGIC);
	uint32_t words[3];
	schema(words);
	for (int i = 0; i < 3; i++) {
		put32(bytes, words[i]);
	}
	put32(bytes, table.size());
	put32(bytes, standard.out.size());
	put32(bytes, quirks.out.size());
	for (const LocalVector<uint8_t> *part : { &table, &standard.out, &quirks.out }) {
		for (uint32_t i = 0; i < part->size(); i++) {
			bytes.push_back((*part)[i]);
		}
	}
	r_out.resize(bytes.size());
	memcpy(r_out.ptrw(), bytes.ptr(), bytes.size());
}

bool UaSnapshot::read_standard(const uint8_t *p_data, size_t p_size, const uint8_t *p_stamp, const String &p_source, CssStyleSheetData &r_sheet, Index *&r_index) {
	r_index = nullptr;
	Sections sections;
	if (!open_sections(p_data, p_size, p_stamp, sections)) {
		return false;
	}
	Pool pool(false);
	if (pool.read_table(sections.strings, sections.strings_end) != sections.strings_end) {
		return false;
	}
	Ar<false> ar(pool);
	ar.p = sections.standard;
	ar.end = sections.standard_end;
	ser_sheet(ar, r_sheet);
	Pointers pointers;
	Index *index = nullptr;
	if (ar.ok) {
		r_sheet.source = p_source;
		pointers.add(r_sheet);
		IndexContext context;
		context.sheets[0] = &r_sheet;
		context.pointers = &pointers;
		index = memnew(Index);
		ser_index(ar, *index, context, nullptr);
	}
	if (!ar.ok || ar.p != ar.end) {
		if (index) {
			memdelete(index);
		}
		r_sheet = CssStyleSheetData();
		return false;
	}
	r_index = index;
	return true;
}

bool UaSnapshot::read_quirks(const uint8_t *p_data, size_t p_size, const uint8_t *p_stamp, const String &p_source, const CssStyleSheetData &p_sheet, const Index &p_standard_index, CssStyleSheetData &r_quirks_sheet, Index *&r_quirks_index) {
	r_quirks_index = nullptr;
	Sections sections;
	if (!open_sections(p_data, p_size, p_stamp, sections)) {
		return false;
	}
	Pool pool(false);
	if (pool.read_table(sections.strings, sections.strings_end) != sections.strings_end) {
		return false;
	}
	Ar<false> ar(pool);
	ar.p = sections.quirks;
	ar.end = sections.quirks_end;
	ser_sheet(ar, r_quirks_sheet);
	Pointers pointers;
	Index *index = nullptr;
	if (ar.ok) {
		r_quirks_sheet.source = p_source;
		pointers.add(p_sheet);
		pointers.add(r_quirks_sheet);
		IndexContext context;
		context.sheets[0] = &p_sheet;
		context.sheets[1] = &r_quirks_sheet;
		context.pointers = &pointers;
		index = memnew(Index);
		ser_index(ar, *index, context, &p_standard_index);
	}
	if (!ar.ok || ar.p != ar.end) {
		if (index) {
			memdelete(index);
		}
		r_quirks_sheet = CssStyleSheetData();
		return false;
	}
	r_quirks_index = index;
	return true;
}

} // namespace HtmlUI
