/**************************************************************************/
/*  style_engine.cpp                                                      */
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

#include "../css/css_stats.h"
#include "../dom/html_fixed_work.h"
#include "../dom/html_limits.h"
#include "presentational_hints.h"
#include "style_engine_impl.h"
#include "ua_media.gen.h"
#include "ua_snapshot.gen.h"
#include "ua_snapshot.h"
#include "ua_stylesheet.gen.h"

#include "core/templates/safe_refcount.h"
#include "core/templates/sort_array.h"

// The cascade (CSS Cascade 5), selector matching through a rule index, inheritance and incremental restyle.

namespace HtmlUI {

namespace {

bool is_css_wide(const CssToken *t, int n, int *r_which = nullptr) {
	const CssToken *only = nullptr;
	for (int i = 0; i < n; i++) {
		if (t[i].type == CSS_TOKEN_WHITESPACE) {
			continue;
		}
		if (only) {
			return false;
		}
		only = &t[i];
	}
	if (!only || only->type != CSS_TOKEN_IDENT) {
		return false;
	}
	static const char *names[] = { "initial", "inherit", "unset", "revert", "revert-layer" };
	for (int i = 0; i < 5; i++) {
		if (css_ascii_eq(only->value, names[i])) {
			if (r_which) {
				*r_which = i;
			}
			return true;
		}
	}
	return false;
}

uint32_t hash_tag(const StringName &p_n) {
	return p_n.hash() ^ 0x9E3779B1u;
}
uint32_t hash_id(const StringName &p_n) {
	return p_n.hash() ^ 0x85EBCA6Bu;
}
uint32_t hash_class(const StringName &p_n) {
	return p_n.hash() ^ 0xC2B2AE35u;
}

// What sibling-index() and sibling-count() answer for one element: the elements of its parent (not the parts a control made, nor text and
// comments) counted from 1. `used` says that a value asked, which keeps the style from being shared with another element.
struct DomTreeCounts : TreeCounts {
	const Dom *dom;
	NodeId node;
	StyleEngine::Impl::TreeCountMemo &memo;
	uint8_t used = 0; // CSS_TREE_INDEX and CSS_TREE_COUNT, as they were asked
	DomTreeCounts(const Dom *p_dom, NodeId p_node, StyleEngine::Impl::TreeCountMemo &p_memo) :
			dom(p_dom), node(p_node), memo(p_memo) {}
	static bool counts(const Node &p_node) {
		return p_node.type == NODE_ELEMENT && !p_node.internal;
	}
	void sync(NodeId p_parent) {
		if (memo.dom != dom || memo.version != dom->get_version() || memo.parent != p_parent) {
			memo.dom = dom;
			memo.version = dom->get_version();
			memo.parent = p_parent;
			memo.count = -1;
			memo.last = INVALID_NODE;
			memo.last_index = 0;
		}
	}
	int sibling_index() override {
		used |= CSS_TREE_INDEX;
		const Node &n = dom->get(node);
		if (n.parent == INVALID_NODE || n.internal) {
			return 1;
		}
		sync(n.parent);
		if (memo.last == node) {
			return memo.last_index; // asked before for this element
		}
		NodeId prev = n.prev_sibling;
		while (prev != INVALID_NODE && !counts(dom->get(prev))) {
			prev = dom->get(prev).prev_sibling;
		}
		int index = 1;
		if (prev != INVALID_NODE && memo.last == prev) {
			index = memo.last_index + 1;
		} else {
			for (NodeId c = prev; c != INVALID_NODE; c = dom->get(c).prev_sibling) {
				if (counts(dom->get(c))) {
					index++;
				}
			}
		}
		memo.last = node;
		memo.last_index = index;
		return index;
	}
	int sibling_count() override {
		used |= CSS_TREE_COUNT;
		const Node &n = dom->get(node);
		if (n.parent == INVALID_NODE || n.internal) {
			return 1;
		}
		sync(n.parent);
		if (memo.count < 0) {
			int count = 0;
			for (NodeId c = dom->get(n.parent).first_child; c != INVALID_NODE; c = dom->get(c).next_sibling) {
				if (counts(dom->get(c))) {
					count++;
				}
			}
			memo.count = count;
		}
		return memo.count;
	}
};

struct CustomLookup : VarLookup {
	const CustomPropertyMap *map;
	CustomLookup(const CustomPropertyMap *p_map) :
			map(p_map) {}
	const CssTokenList *lookup(const StringName &p_name) override {
		return map ? map->get(p_name) : nullptr;
	}
};

// Resolves the custom properties of one element: inherited map, registered initial values, declared values with var()
// substitution and cycle detection (CSS Variables 1 section 3).
struct CustomResolver : VarLookup {
	const HashMap<StringName, Winner> *raw = nullptr;
	const CustomPropertyMap *parent = nullptr;
	Ref<CustomPropertyMap> out;
	HashMap<StringName, int> state;
	HashSet<StringName> invalid;
	Vector<StringName> stack;
	// Registered properties (@property): the registry, and the context their values are computed in.
	const HashMap<StringName, RegisteredProperty> *registered = nullptr;
	const StyleContext *ctx = nullptr;
	// Registered values with font relative units, as they were declared: computed again once font-size is known.
	HashMap<StringName, CssTokenList> font_dependent;

	// The value of a registered property that is not declared, invalid or does not match its syntax.
	void set_initial(const StringName &p_name, const RegisteredProperty &p_rp) {
		if (p_rp.has_initial) {
			out->set(p_name, p_rp.initial);
		} else {
			out->erase(p_name);
		}
	}

	// Computes every font dependent registered value again against the element's own font (call after font-size).
	void recompute_font_dependent() {
		for (const KeyValue<StringName, CssTokenList> &kv : font_dependent) {
			const RegisteredProperty *rp = registered->getptr(kv.key);
			CssTokenList computed;
			if (!rp || !css_syntax_compute(rp->syntax, kv.value, *ctx, computed)) {
				continue;
			}
			out->set(kv.key, computed);
		}
	}

	const CssTokenList *lookup(const StringName &p_name) override {
		const Winner *w = raw->getptr(p_name);
		if (w) {
			resolve(p_name, *w);
			if (invalid.has(p_name)) {
				return nullptr;
			}
		}
		return out->get(p_name);
	}

	void resolve(const StringName &p_name, const Winner &p_winner) {
		const int *st = state.getptr(p_name);
		if (st && *st == 2) {
			return;
		}
		if (st && *st == 1) {
			int at = stack.find(p_name);
			for (int i = MAX(at, 0); i < stack.size(); i++) {
				invalid.insert(stack[i]);
			}
			return;
		}
		if (stack.size() >= CSS_MAX_VAR_CHAIN) {
			// --a0: var(--a1); --a1: var(--a2); ... 60000 deep recursed once per link and overflowed the stack. The link that
			// is too deep is invalid, and so is everything above it (its var() has no value).
			WARN_PRINT_ONCE(vformat("HtmlView: custom properties refer to each other more than %d deep (html_ui limit); the chain is invalid.", CSS_MAX_VAR_CHAIN));
			invalid.insert(p_name);
			state[p_name] = 2;
			return;
		}
		state[p_name] = 1;
		stack.push_back(p_name);
		const ExpandedDecl &d = *p_winner.decl;
		CssTokenList value;
		bool ok = true;
		int which = -1;
		if (is_css_wide(d.value.ptr(), d.value.size(), &which)) {
			if (which == 0) {
				ok = false; // initial: the guaranteed-invalid value.
			} else {
				const CssTokenList *pv = parent ? parent->get(p_name) : nullptr;
				if (pv) {
					value = *pv;
				} else {
					ok = false;
				}
			}
		} else if (d.has_var) {
			ok = css_substitute_var(d.value.ptr(), d.value.size(), *this, value);
		} else {
			value = d.value;
		}
		stack.resize(stack.size() - 1);
		if (invalid.has(p_name)) {
			ok = false;
		}
		state[p_name] = 2;
		const RegisteredProperty *rp = registered ? registered->getptr(p_name) : nullptr;
		if (rp) {
			if (ok && which == 2 && !rp->inherits) {
				ok = false; // unset on a property that does not inherit: its initial value.
			}
			if (ok && !rp->syntax.universal) {
				CssTokenList computed;
				if (css_syntax_compute(rp->syntax, value, *ctx, computed)) {
					if (css_value_has_font_relative_units(value)) {
						font_dependent[p_name] = value;
					}
					value = computed;
				} else {
					ok = false; // Invalid at computed-value time: the initial value.
				}
			}
			if (!ok) {
				set_initial(p_name, *rp);
				return;
			}
		}
		if (ok) {
			out->set(p_name, value);
		} else {
			out->erase(p_name);
		}
	}
};

template <typename F>
void each_match(StyleEngine::Impl &I, const Dom &p_dom, NodeId p_node, PseudoElement p_pseudo, const AncestorFilter *p_filter, F p_fn) {
	const Node &n = p_dom.get(p_node);
	// The user-agent index the views share and the view's own (its author rules), one bucket of each in turn, the user-agent one first:
	// the order of the old single index, where the user-agent rules were registered before the author's.
	const StyleEngine::Impl::RuleIndex *indexes[2] = { I.ua_index ? &I.ua_index->rules : nullptr, &I.tix().rules };
	StyleEngine::Impl::MatchScratch &scratch = I.match_scratch.make();
	StyleEngine::MatchStats &stats = scratch.stats;
	if (p_pseudo == PSEUDO_ELEMENT_NONE) {
		stats.elements++;
	} else {
		stats.pseudo_cascades++;
	}
	StyleScratch &styles = style_scratch();
	auto try_list = [&](const StyleEngine::Impl::RuleIndex &R, const LocalVector<int> &p_list, bool p_universal = false, LocalVector<uint32_t> *p_stamps = nullptr) {
		for (int si : p_list) {
			const IndexedSelector &s = R.selectors[si];
			if (s.pseudo != p_pseudo) {
				continue;
			}
			if (p_stamps) {
				if ((*p_stamps)[si] == styles.match_epoch) {
					continue; // (a selector listed under several names of its subject: once for an element)
				}
				(*p_stamps)[si] = styles.match_epoch;
			}
			stats.candidates++;
			if (p_universal) {
				stats.universal++;
			}
			if (p_pseudo != PSEUDO_ELEMENT_NONE) {
				stats.pseudo_candidates++;
			}
			if (p_filter) {
				bool ok = true;
				for (int k = 0; k < s.hash_count; k++) {
					if (!p_filter->may_contain(s.hashes[k])) {
						ok = false;
						break;
					}
				}
				if (!ok) {
					continue;
				}
			}
			const DeclSet &matched = R.sets[s.set];
			uint32_t distance = UINT32_MAX;
			stats.tests++;
			if (p_pseudo != PSEUDO_ELEMENT_NONE) {
				stats.pseudo_tests++;
			}
			if (matched.scope_conds.is_empty()) {
				if (!css_selector_matches(*s.selector, p_dom, p_node)) {
					continue;
				}
			} else if (!I.scoped_match(p_dom, p_node, *s.selector, matched, distance)) {
				continue;
			}
			if (!matched.container_conds.is_empty() && !I.container_conditions_match(p_dom, p_node, p_pseudo, matched)) {
				continue;
			}
			p_fn(s, matched, distance);
		}
	};
	LocalVector<uint32_t> *stamps = styles.match_stamps;
	if (++styles.match_epoch == 0) {
		for (int i = 0; i < 2; i++) {
			for (uint32_t &x : stamps[i]) {
				x = 0;
			}
		}
		styles.match_epoch = 1;
	}
	for (int i = 0; i < 2; i++) {
		if (indexes[i] && stamps[i].size() < indexes[i]->selectors.size()) {
			const uint32_t old_size = stamps[i].size();
			stamps[i].resize(indexes[i]->selectors.size());
			for (uint32_t k = old_size; k < stamps[i].size(); k++) {
				stamps[i][k] = 0;
			}
		}
	}
	if (I.brute_force_matching && !n.internal) {
		// A test: every selector against the element, whatever bucket it is in.
		LocalVector<int> all;
		for (const StyleEngine::Impl::RuleIndex *R : indexes) {
			if (R) {
				all.clear();
				for (uint32_t i = 0; i < R->selectors.size(); i++) {
					all.push_back(i);
				}
				try_list(*R, all);
			}
		}
		return;
	}
	if (p_pseudo != PSEUDO_ELEMENT_NONE) {
		const uint32_t bit = 1u << p_pseudo;
		for (int i = 0; i < 2; i++) {
			const StyleEngine::Impl::RuleIndex *R = indexes[i];
			if (!R) {
				continue;
			}
			if (!R->finalized) {
				try_list(*R, R->pseudo_selectors[p_pseudo]);
				continue;
			}
			LocalVector<uint32_t> *st = &stamps[i];
			if (n.id != StringName() && !R->keyed->pe_by_id.is_empty()) {
				const StyleEngine::Impl::RuleIndex::KeyedList *kl = R->keyed->pe_by_id.getptr(I.quirk_name(n.id));
				if (kl && (kl->pseudo_mask & bit)) {
					try_list(*R, kl->list, false, st);
				}
			}
			if (!R->keyed->pe_by_class.is_empty()) {
				for (const StringName &c : n.classes) {
					const StyleEngine::Impl::RuleIndex::KeyedList *kl = R->keyed->pe_by_class.getptr(I.quirk_name(c));
					if (kl && (kl->pseudo_mask & bit)) {
						try_list(*R, kl->list, false, st);
					}
				}
			}
			if (n.tag != StringName() && !R->keyed->pe_by_tag.is_empty()) {
				const StyleEngine::Impl::RuleIndex::KeyedList *kl = R->keyed->pe_by_tag.getptr(n.tag);
				if (kl && (kl->pseudo_mask & bit)) {
					try_list(*R, kl->list, false, st);
				}
			}
			if (!R->keyed->pe_by_attr.is_empty()) {
				for (const Attribute &a : n.attributes) {
					const StyleEngine::Impl::RuleIndex::KeyedList *kl = R->keyed->pe_by_attr.getptr(a.name);
					if (kl && (kl->pseudo_mask & bit)) {
						try_list(*R, kl->list, false, st);
					}
				}
			}
			if (R->keyed->pe_universal.pseudo_mask & bit) {
				try_list(*R, R->keyed->pe_universal.list, false, st);
			}
		}
		return;
	}
	if (n.internal) {
		// A part of a form control answers only to the rules that name it.
		for (const StyleEngine::Impl::RuleIndex *R : indexes) {
			const LocalVector<int> *l = R ? R->by_tag.getptr(n.tag) : nullptr;
			if (l) {
				try_list(*R, *l);
			}
		}
		return;
	}
	if (n.id != StringName()) {
		const StringName id = I.quirk_name(n.id);
		for (const StyleEngine::Impl::RuleIndex *R : indexes) {
			const LocalVector<int> *l = R ? R->by_id.getptr(id) : nullptr;
			if (l) {
				try_list(*R, *l);
			}
		}
	}
	for (const StringName &c : n.classes) {
		const StringName name = I.quirk_name(c);
		for (const StyleEngine::Impl::RuleIndex *R : indexes) {
			const LocalVector<int> *l = R ? R->by_class.getptr(name) : nullptr;
			if (l) {
				try_list(*R, *l);
			}
		}
	}
	if (n.tag != StringName()) {
		for (const StyleEngine::Impl::RuleIndex *R : indexes) {
			const LocalVector<int> *l = R ? R->by_tag.getptr(n.tag) : nullptr;
			if (l) {
				try_list(*R, *l);
			}
		}
	}
	for (int i = 0; i < 2; i++) {
		const StyleEngine::Impl::RuleIndex *R = indexes[i];
		if (!R) {
			continue;
		}
		if (!R->finalized) {
			try_list(*R, R->universal, true);
			continue;
		}
		// The selectors with no plain name on their subject, found by what the subject needs (task 681).
		LocalVector<uint32_t> *st = &stamps[i];
		if (n.id != StringName() && !R->keyed->alt_by_id.is_empty()) {
			if (const StyleEngine::Impl::RuleIndex::KeyedList *kl = R->keyed->alt_by_id.getptr(I.quirk_name(n.id))) {
				try_list(*R, kl->list, false, st);
			}
		}
		if (!R->keyed->alt_by_class.is_empty()) {
			for (const StringName &c : n.classes) {
				if (const StyleEngine::Impl::RuleIndex::KeyedList *kl = R->keyed->alt_by_class.getptr(I.quirk_name(c))) {
					try_list(*R, kl->list, false, st);
				}
			}
		}
		if (n.tag != StringName() && !R->keyed->alt_by_tag.is_empty()) {
			if (const StyleEngine::Impl::RuleIndex::KeyedList *kl = R->keyed->alt_by_tag.getptr(n.tag)) {
				try_list(*R, kl->list, false, st);
			}
		}
		if (!R->keyed->alt_by_attr.is_empty()) {
			for (const Attribute &a : n.attributes) {
				if (const StyleEngine::Impl::RuleIndex::KeyedList *kl = R->keyed->alt_by_attr.getptr(a.name)) {
					try_list(*R, kl->list, false, st);
				}
			}
		}
		try_list(*R, R->keyed->universal_rest, true);
	}
}

bool selector_is_structural(const Selector &s);
bool selector_reads_from_end(const Selector &s);

// Whether a compound reads where its element stands counting from the end, past its neighbour: a child added or taken at the end of the list
// then changes elements far from it (:nth-last-child(odd)), which the Dom's marks of the neighbour do not reach.
bool simple_reads_from_end(const SimpleSelector &ss) {
	if (ss.type != SEL_PSEUDO_CLASS) {
		return false;
	}
	switch (ss.pseudo) {
		case PSEUDO_NTH_LAST_CHILD:
		case PSEUDO_NTH_LAST_OF_TYPE:
		case PSEUDO_LAST_OF_TYPE:
		case PSEUDO_ONLY_OF_TYPE:
			return true;
		default:
			break;
	}
	if (ss.argument() && ss.pseudo != PSEUDO_HAS) {
		for (const Selector &inner : ss.argument()->selectors) {
			if (selector_reads_from_end(inner)) {
				return true;
			}
		}
	}
	return false;
}

bool selector_reads_from_end(const Selector &s) {
	for (const CompoundSelector &c : s.compounds) {
		for (const SimpleSelector &ss : c.simple) {
			if (simple_reads_from_end(ss)) {
				return true;
			}
		}
	}
	return false;
}

bool selector_is_structural_simple(const SimpleSelector &ss) {
	switch (ss.pseudo) {
		case PSEUDO_EMPTY:
		case PSEUDO_FIRST_CHILD:
		case PSEUDO_LAST_CHILD:
		case PSEUDO_ONLY_CHILD:
		case PSEUDO_FIRST_OF_TYPE:
		case PSEUDO_LAST_OF_TYPE:
		case PSEUDO_ONLY_OF_TYPE:
		case PSEUDO_NTH_CHILD:
		case PSEUDO_NTH_LAST_CHILD:
		case PSEUDO_NTH_OF_TYPE:
		case PSEUDO_NTH_LAST_OF_TYPE:
			return true;
		default:
			break;
	}
	if (ss.argument() && ss.pseudo != PSEUDO_HAS) { // A :has() argument is read forward from the anchor: the :has() index watches it.
		for (const Selector &inner : ss.argument()->selectors) {
			if (selector_is_structural(inner)) {
				return true;
			}
		}
	}
	return false;
}

bool selector_is_structural(const Selector &s) {
	for (const CompoundSelector &c : s.compounds) {
		if (c.combinator == COMBINATOR_NEXT_SIBLING || c.combinator == COMBINATOR_SUBSEQUENT_SIBLING) {
			return true;
		}
		for (const SimpleSelector &ss : c.simple) {
			if (ss.type != SEL_PSEUDO_CLASS) {
				continue;
			}
			switch (ss.pseudo) {
				case PSEUDO_EMPTY:
				case PSEUDO_FIRST_CHILD:
				case PSEUDO_LAST_CHILD:
				case PSEUDO_ONLY_CHILD:
				case PSEUDO_FIRST_OF_TYPE:
				case PSEUDO_LAST_OF_TYPE:
				case PSEUDO_ONLY_OF_TYPE:
				case PSEUDO_NTH_CHILD:
				case PSEUDO_NTH_LAST_CHILD:
				case PSEUDO_NTH_OF_TYPE:
				case PSEUDO_NTH_LAST_OF_TYPE:
					return true;
				default:
					break;
			}
			if (ss.argument() && ss.pseudo != PSEUDO_HAS) {
				for (const Selector &inner : ss.argument()->selectors) {
					if (selector_is_structural(inner)) {
						return true;
					}
				}
			}
		}
	}
	return false;
}

// ---- The names a subject can be looked up by ----

// One name an element is looked up by: its id, a class, its tag, or the name of an attribute it carries.
struct SubjectKey {
	SimpleSelectorType type = SEL_UNIVERSAL;
	StringName name;
};

// The names a compound can be found by, as few as possible: an element the compound matches has one of them. Its own id, class or tag
// (one of them, the most selective); else the names of a `:is()` or `:where()` whose every alternative has some (a nested `&:hover` is
// `:is(.card):hover`); else, when p_attributes allows, an attribute it needs. Nothing when it has none: it may match any element.
void compound_subject_keys(const CompoundSelector &p_compound, bool p_attributes, LocalVector<SubjectKey> &r_keys, int p_depth = 0) {
	const SimpleSelector *key_id = nullptr, *key_class = nullptr, *key_tag = nullptr, *key_attr = nullptr;
	for (const SimpleSelector &ss : p_compound.simple) {
		if (ss.type == SEL_ID && !key_id) {
			key_id = &ss;
		} else if (ss.type == SEL_CLASS && !key_class) {
			key_class = &ss;
		} else if (ss.type == SEL_TYPE && !key_tag) {
			key_tag = &ss;
		} else if (ss.type == SEL_ATTRIBUTE && !key_attr) {
			// (the attributes the Dom keeps apart from its list are looked at the way they always were)
			if (ss.name != SNAME("class") && ss.name != SNAME("id") && ss.name != SNAME("style")) {
				key_attr = &ss;
			}
		}
	}
	const SimpleSelector *key = key_id ? key_id : (key_class ? key_class : key_tag);
	if (key) {
		SubjectKey k;
		k.type = key->type;
		k.name = key->name;
		r_keys.push_back(k);
		return;
	}
	if (p_depth < 3) {
		for (const SimpleSelector &ss : p_compound.simple) {
			if (ss.type != SEL_PSEUDO_CLASS || (ss.pseudo != PSEUDO_IS && ss.pseudo != PSEUDO_WHERE) || !ss.argument() || ss.argument()->selectors.is_empty()) {
				continue;
			}
			// Every alternative names something (its own subject), or this one cannot say where to look.
			LocalVector<SubjectKey> found;
			bool all = true;
			for (const Selector &alt : ss.argument()->selectors) {
				if (alt.compounds.is_empty() || alt.pseudo_element != PSEUDO_ELEMENT_NONE) {
					all = false;
					break;
				}
				const uint32_t before = found.size();
				compound_subject_keys(alt.compounds.back(), p_attributes, found, p_depth + 1);
				if (found.size() == before) {
					all = false;
					break;
				}
			}
			if (all && found.size() <= 16) {
				for (const SubjectKey &k : found) {
					r_keys.push_back(k);
				}
				return;
			}
		}
	}
	if (key_attr && p_attributes) {
		SubjectKey k;
		k.type = SEL_ATTRIBUTE;
		k.name = StringName(String(key_attr->name).to_lower());
		r_keys.push_back(k);
	}
}

// ---- What the sheets read of where an element stands among its siblings (SiblingReads) ----

// The reads of one pseudo-class on its own element.
uint8_t pseudo_sibling_reads(PseudoClass p_pseudo) {
	switch (p_pseudo) {
		case PSEUDO_FIRST_CHILD:
			return SiblingReads::NEXT;
		case PSEUDO_LAST_CHILD:
			return SiblingReads::PREVIOUS;
		case PSEUDO_ONLY_CHILD:
			return SiblingReads::NEXT | SiblingReads::PREVIOUS;
		case PSEUDO_NTH_CHILD:
		case PSEUDO_NTH_OF_TYPE:
		case PSEUDO_FIRST_OF_TYPE:
			return SiblingReads::LATER;
		case PSEUDO_NTH_LAST_CHILD: // (the engine restyles every child of a parent whose list changed for these four: this is for the rest of the page)
		case PSEUDO_NTH_LAST_OF_TYPE:
		case PSEUDO_LAST_OF_TYPE:
		case PSEUDO_ONLY_OF_TYPE:
			return SiblingReads::NEXT | SiblingReads::PREVIOUS | SiblingReads::LATER;
		case PSEUDO_EMPTY:
			return SiblingReads::EMPTY;
		default:
			return 0;
	}
}

// Whether a selector, nested in an argument, reads the siblings or the position of its element in any way.
bool nested_reads_siblings(const Selector &p_selector) {
	for (int start = 0; start < p_selector.compounds.parts.size(); start = p_selector.compounds.next_start(start)) {
		const CompoundSelector c = p_selector.compounds.at_start(start);
		if (start > 0 && (c.combinator == COMBINATOR_NEXT_SIBLING || c.combinator == COMBINATOR_SUBSEQUENT_SIBLING)) {
			return true;
		}
		for (const SimpleSelector &ss : c.simple) {
			if (ss.type != SEL_PSEUDO_CLASS) {
				continue;
			}
			if (pseudo_sibling_reads(ss.pseudo) != 0) {
				return true;
			}
			if (ss.argument()) {
				for (const Selector &inner : ss.argument()->selectors) {
					if (nested_reads_siblings(inner)) {
						return true;
					}
				}
			}
		}
	}
	return false;
}

// Adds what one selector reads to r_reads: for each compound, the siblings it can be changed by, under the names the compound is found by.
void collect_sibling_reads(const Selector &p_selector, bool p_quirks, SiblingReads &r_reads, uint8_t p_subject_bits = 0) {
	auto add = [&](const CompoundSelector &p_compound, uint8_t p_bits) {
		if (p_bits == 0) {
			return;
		}
		LocalVector<SubjectKey> keys;
		compound_subject_keys(p_compound, false, keys);
		if (keys.is_empty()) {
			r_reads.unkeyed |= p_bits;
			return;
		}
		for (const SubjectKey &k : keys) {
			HashMap<StringName, uint8_t> *map = k.type == SEL_ID ? &r_reads.ids : (k.type == SEL_CLASS ? &r_reads.classes : &r_reads.tags);
			const StringName name = (k.type == SEL_TYPE || !p_quirks) ? k.name : StringName(String(k.name).to_lower());
			(*map)[name] |= p_bits;
		}
	};
	bool changeable = false; // the compound before the one in hand can start or stop matching when the siblings change
	const CompoundArray &compounds = p_selector.compounds;
	for (int start = 0; start < compounds.parts.size(); start = compounds.next_start(start)) {
		const CompoundSelector c = compounds.at_start(start);
		uint8_t bits = 0;
		for (const SimpleSelector &ss : c.simple) {
			if (ss.type != SEL_PSEUDO_CLASS) {
				continue;
			}
			bits |= pseudo_sibling_reads(ss.pseudo);
			if (ss.argument()) {
				bool nested = false;
				for (const Selector &inner : ss.argument()->selectors) {
					nested = nested || nested_reads_siblings(inner);
				}
				if (nested) {
					if (ss.pseudo == PSEUDO_HAS) {
						r_reads.unkeyed |= SiblingReads::ALL; // the :has() index watches the child list, but what it asks of the siblings is not keyed
					} else {
						bits |= SiblingReads::ALL;
					}
				}
			}
		}
		const bool linked = start > 0 && (c.combinator == COMBINATOR_NEXT_SIBLING || c.combinator == COMBINATOR_SUBSEQUENT_SIBLING);
		if (linked) {
			bits |= c.combinator == COMBINATOR_NEXT_SIBLING ? SiblingReads::NEXT : SiblingReads::LATER;
			if (changeable) {
				bits |= SiblingReads::LATER; // `a + b + c`, `:first-child + b`: a change two places away can move it
			}
		}
		add(c, bits);
		changeable = bits != 0 || (changeable && linked);
	}
	if (!compounds.is_empty()) {
		add(compounds.back(), p_subject_bits); // (what the declarations of the rule read of the subject: sibling-index() and sibling-count())
	}
}

} // namespace

// Adds what the selectors of one index read to r_reads.
void StyleEngine::Impl::collect_rule_sibling_reads(const RuleIndex &p_rules, bool p_quirks, SiblingReads &r_reads) {
	// What a rule's declarations read of where the element stands: a sibling-index() follows what comes before it (the ones after a
	// change), a sibling-count() every one of the list.
	FixedWork::sibling_read_selectors += p_rules.selectors.size();
	LocalVector<uint8_t> set_reads;
	set_reads.resize(p_rules.sets.size());
	for (uint32_t i = 0; i < p_rules.sets.size(); i++) {
		uint8_t bits = 0;
		for (const ExpandedDecl &d : p_rules.sets[i].decls) {
			bits |= ((d.tree_counts & CSS_TREE_INDEX) ? SiblingReads::LATER : 0) | ((d.tree_counts & CSS_TREE_COUNT) ? SiblingReads::COUNT : 0);
		}
		set_reads[i] = bits;
	}
	for (const IndexedSelector &is : p_rules.selectors) {
		if (is.selector) {
			collect_sibling_reads(*is.selector, p_quirks, r_reads, is.set >= 0 && (uint32_t)is.set < set_reads.size() ? set_reads[is.set] : 0);
		}
	}
}

// ---- Validation helpers shared with @supports and script-set properties ----

bool css_declaration_is_valid(const StringName &p_name, const CssTokenList &p_value) {
	css_work_add(g_css_work.validity_checks);
	if (String(p_name).begins_with("--")) {
		return true;
	}
	CssProp p = css_property_from_name(p_name);
	if (p == CSS_PROP_INVALID || p_value.is_empty()) {
		return false;
	}
	if (css_has_var_function(p_value) || is_css_wide(p_value.ptr(), p_value.size())) {
		return true;
	}
	// sibling-index() and sibling-count() are checked as the number 1: what a property takes an integer for, or a calc() of one
	CssTokenList counted;
	const CssTokenList *value = &p_value;
	if (css_tree_functions(p_value) != 0) {
		if (!css_replace_tree_functions(p_value.ptr(), p_value.size(), 1, 1, counted)) {
			return false;
		}
		value = &counted;
	}
	ComputedStyle scratch;
	StyleContext ctx;
	ctx.style = &scratch;
	if (!css_is_shorthand(p)) {
		return css_apply_longhand(p, value->ptr(), value->size(), ctx);
	}
	Vector<LonghandValue> parts;
	if (!css_expand_shorthand(p, *value, ctx, parts)) {
		return false;
	}
	ComputedStyle s2; // one for all the parts: each longhand is written whole, and a part is valid or not whatever the one before wrote
	for (const LonghandValue &lv : parts) {
		ctx.style = &s2;
		if (!is_css_wide(lv.value.ptr(), lv.value.size()) && !css_apply_longhand(lv.prop, lv.value.ptr(), lv.value.size(), ctx)) {
			return false;
		}
	}
	return true;
}

// ---- Index ----

StyleContext StyleEngine::Impl::make_context(ComputedStyle &p_style, const ComputedStyle *p_parent, const Dom *p_dom, NodeId p_node) const {
	StyleContext c;
	c.style = &p_style;
	c.parent = p_parent;
	c.root_font_size = root_font_size;
	c.text_scale = env.text_scale;
	c.device_pixel_ratio = env.device_pixel_ratio;
	c.prefers_dark = env.prefers_dark;
	c.allow_hdr_colors = env.allow_hdr_colors;
	c.viewport_w = env.viewport_size.x;
	c.viewport_h = env.viewport_size.y;
	c.base_path = &base_path;
	c.dom = p_dom;
	c.node = p_node;
	c.quirks = quirks_mode;
	return c;
}

// Whether a value mentions a container query length unit (cqw, cqh, cqi, cqb, cqmin, cqmax).
static bool tokens_use_cq_units(const CssTokenList &p_tokens) {
	for (const CssToken &t : p_tokens) {
		if (t.type == CSS_TOKEN_DIMENSION && t.value.length() >= 3 && (t.value[0] == 'c' || t.value[0] == 'C') && (t.value[1] == 'q' || t.value[1] == 'Q')) {
			const String u = t.value.to_lower();
			if (u == "cqw" || u == "cqh" || u == "cqi" || u == "cqb" || u == "cqmin" || u == "cqmax") {
				return true;
			}
		}
	}
	return false;
}

// ---- Container queries ----

const ContainerInfo *StyleEngine::Impl::find_container(const Dom &p_dom, NodeId p_start, const StringName &p_name, uint8_t p_axes) const {
	for (NodeId n = p_start; n != INVALID_NODE; n = p_dom.get(n).parent) {
		const ContainerInfo *ci = containers.getptr(n);
		if (!ci) {
			continue;
		}
		if (p_name != StringName() && !ci->names.has(p_name)) {
			continue;
		}
		if ((ci->axes & p_axes) != p_axes) {
			continue;
		}
		return ci;
	}
	return nullptr;
}

bool StyleEngine::Impl::container_condition_matches(const ContainerCondition &p_cond, const ContainerInfo &p_info, float p_width, float p_height) const {
	ContainerQueryInput in;
	in.width = p_width;
	in.height = p_height;
	in.font_size = p_info.font_size;
	in.anchored_known = p_info.has_anchor_state;
	in.fallback_used = p_info.fallback_used;
	in.fallback = p_info.fallback;
	in.side = p_info.side;
	in.corner = p_info.corner;
	in.writing = p_info.writing;
	return css_container_query_matches(p_cond.rule->at().prelude, !p_cond.rule->at().name.is_empty(), in, env, root_font_size);
}

bool StyleEngine::Impl::container_conditions_match(const Dom &p_dom, NodeId p_node, PseudoElement p_pseudo, const DeclSet &p_set) const {
	// A pseudo-element queries from its originating element (which may be the container); an element from its parent.
	const NodeId start = p_pseudo != PSEUDO_ELEMENT_NONE ? p_node : p_dom.get(p_node).parent;
	for (int ci : p_set.container_conds) {
		const ContainerCondition &cond = container_conditions[ci];
		if (cond.axes == 0) {
			return false; // Nothing a size container answers (style() and scroll-state() queries).
		}
		const ContainerInfo *info = find_container(p_dom, start, cond.name, cond.axes);
		if (!info || ((cond.axes & (CONTAINER_AXIS_INLINE | CONTAINER_AXIS_BLOCK)) && !info->has_size) || ((cond.axes & CONTAINER_AXIS_ANCHORED) && !info->has_anchor_state) || !container_condition_matches(cond, *info, info->width, info->height)) {
			return false;
		}
	}
	return true;
}

bool StyleEngine::Impl::note_container(NodeId p_node, const ComputedStyle &p_style) {
	const uint8_t axes = p_style.query_axes();
	if (axes == 0) {
		return containers.erase(p_node);
	}
	ContainerInfo *ci = containers.getptr(p_node);
	if (!ci) {
		ci = &containers[p_node];
		ci->axes = axes;
		ci->names = p_style.misc().container_names;
		ci->font_size = p_style.font_size;
		return true;
	}
	const bool changed = ci->axes != axes || !(ci->names == p_style.misc().container_names) || ci->font_size != p_style.font_size;
	ci->axes = axes;
	ci->names = p_style.misc().container_names;
	ci->font_size = p_style.font_size;
	return changed;
}

void StyleEngine::Impl::resolve_cq_context(StyleContext &r_ctx, const Dom *p_dom, NodeId p_node, bool p_inclusive) const {
	if (!p_dom || p_node == INVALID_NODE || containers.is_empty()) {
		return;
	}
	bool got_inline = false, got_block = false;
	for (NodeId n = p_inclusive ? p_node : p_dom->get(p_node).parent; n != INVALID_NODE && !(got_inline && got_block); n = p_dom->get(n).parent) {
		const ContainerInfo *ci = containers.getptr(n);
		if (!ci || !ci->has_size) {
			continue;
		}
		if (!got_inline && (ci->axes & CONTAINER_AXIS_INLINE)) {
			r_ctx.cq_width = ci->width;
			got_inline = true;
		}
		if (!got_block && (ci->axes & CONTAINER_AXIS_BLOCK)) {
			r_ctx.cq_height = ci->height;
			got_block = true;
		}
	}
}

bool StyleEngine::Impl::cascade_uses_cq(const CascadeResult &p_cascade) const {
	for (uint16_t p : p_cascade.touched) {
		const ExpandedDecl *d = p_cascade.winners[p].decl;
		if (d && (d->uses_cq || (custom_cq && d->has_var))) {
			return true;
		}
	}
	if (custom_cq) {
		for (const KeyValue<StringName, Winner> &kv : p_cascade.custom) {
			if (kv.value.decl && kv.value.decl->uses_cq) {
				return true;
			}
		}
	}
	return false;
}

namespace {

// The built-in sheets, parsed once however many views and engines there are: parsing them was a third of a new view's first update.
// Freed by StyleEngine::release_shared_sheets() when the module goes away (a StringName in them must not outlive the engine's own).
Mutex ua_sheet_mutex;
CssStyleSheetData *ua_sheet_shared[2] = { nullptr, nullptr };
bool ua_snapshot_disabled = false; // tests: parse the sheets even though a snapshot is embedded

// The same sheets indexed, once each (StyleEngine::Impl::UaIndex). Locked before ua_sheet_mutex, never after it.
Mutex ua_index_mutex;
StyleEngine::Impl::UaIndex *ua_index_shared[2] = { nullptr, nullptr };
bool ua_index_built[2] = { false, false };

// The indexes of style sheets made so far that views can share (Impl::SharedIndex), the cache's own reference to each.
Mutex shared_index_mutex;
LocalVector<StyleEngine::Impl::SharedIndex *> shared_indexes;
const uint32_t MAX_SHARED_INDEXES = 32;
SafeNumeric<uint64_t> shared_index_hits;
SafeNumeric<uint64_t> shared_index_builds;

// The text of the two sheets (the standard one is style/ua_stylesheet.css and style/ua_media.css, the media controls).
String ua_sheet_source(bool p_quirks) {
	if (p_quirks) {
		// A table does not inherit the text properties of the page, a form keeps the margin the old browsers gave it and an aligned image
		// keeps 3px from the text beside it
		// (Quirks Mode Standard, "The Table Cell..." and "The Tables Inherit Color from Body Quirk"; measured against Chrome).
		return String::utf8("table { font-weight: initial; font-style: initial; font-variant: initial; font-size: initial; line-height: initial; white-space: initial; text-align: initial; text-indent: initial }\nform { margin-bottom: 1em }\nimg[align=\"left\" i] { margin-right: 3px }\nimg[align=\"right\" i] { margin-left: 3px }");
	}
	// (the two texts are plain ASCII, which a loop copies much faster than String::utf8() decodes and the two joins copy: 0.4 ms of the 1.3 the
	// whole sheet took to read back)
	const size_t first_length = sizeof(css_ua_stylesheet_text) - 1, second_length = sizeof(css_ua_media_text) - 1;
	bool ascii = true;
	for (size_t i = 0; i < first_length && ascii; i++) {
		ascii = (uint8_t)css_ua_stylesheet_text[i] < 0x80;
	}
	for (size_t i = 0; i < second_length && ascii; i++) {
		ascii = (uint8_t)css_ua_media_text[i] < 0x80;
	}
	if (!ascii) {
		return String::utf8(css_ua_stylesheet_text) + "\n" + String::utf8(css_ua_media_text);
	}
	String text;
	text.resize_uninitialized(first_length + 1 + second_length + 1);
	char32_t *w = text.ptrw();
	for (size_t i = 0; i < first_length; i++) {
		w[i] = (uint8_t)css_ua_stylesheet_text[i];
	}
	w[first_length] = '\n';
	for (size_t i = 0; i < second_length; i++) {
		w[first_length + 1 + i] = (uint8_t)css_ua_media_text[i];
	}
	w[first_length + 1 + second_length] = 0;
	return text;
}

// What UaSnapshot::read_standard() and read_quirks() made of the embedded snapshot, for build_ua_index() to take: the index that goes with
// each sheet. Locked with ua_sheet_mutex.
StyleEngine::Impl::UaIndex *ua_snapshot_index[2] = { nullptr, nullptr };
bool ua_snapshot_loaded[2] = { false, false }; // the sheet came out of the snapshot
const StyleEngine::Impl::UaIndex *ua_snapshot_standard = nullptr; // the standard index it made (the quirks index is a part of it again), wherever that now lives

const CssStyleSheetData *shared_ua_sheet(bool p_quirks) {
	MutexLock lock(ua_sheet_mutex);
	CssStyleSheetData *&sheet = ua_sheet_shared[p_quirks ? 1 : 0];
	if (!sheet) {
		sheet = memnew(CssStyleSheetData);
		// The sheet and its index were made at build time (style/ua_snapshot.h): reading them back is most of what parsing and registering cost.
		bool loaded = false;
		if (css_ua_snapshot_size > 0 && !ua_snapshot_disabled) {
			if (!p_quirks) {
				loaded = UaSnapshot::read_standard(css_ua_snapshot_data, css_ua_snapshot_size, css_ua_sources_hash, String(), *sheet, ua_snapshot_index[0]);
			} else {
				const CssStyleSheetData *standard = shared_ua_sheet(false);
				loaded = ua_snapshot_standard && UaSnapshot::read_quirks(css_ua_snapshot_data, css_ua_snapshot_size, css_ua_sources_hash, String(), *standard, *ua_snapshot_standard, *sheet, ua_snapshot_index[1]);
			}
			ua_snapshot_loaded[p_quirks ? 1 : 0] = loaded;
			if (loaded && !p_quirks) {
				ua_snapshot_standard = ua_snapshot_index[0];
			}
			if (!loaded) {
				print_verbose("HtmlUI: the user-agent style sheet's snapshot is not this build's (style/ua_snapshot.bin is stale): parsing the sheet.");
			}
		}
		if (!loaded) {
			css_parse_stylesheet(ua_sheet_source(p_quirks), *sheet);
		}
		// The text is made again when a tool asks for it (CssStyleSheetData::get_source()): the sheet is shared by every view, and its text,
		// widened to four bytes a character, was 340 KB of heap that no game reads.
		sheet->source = String();
		sheet->ua_source = p_quirks ? 2 : 1;
	}
	return sheet;
}

// Whether a sheet is one of those two: its declarations are known to be valid, so expanding them does not check each against a scratch style.
bool is_shared_ua_sheet(const CssStyleSheetData *p_sheet) {
	return p_sheet && (p_sheet == ua_sheet_shared[0] || p_sheet == ua_sheet_shared[1]);
}

} // namespace

String css_user_agent_source(bool p_quirks) {
	return ua_sheet_source(p_quirks);
}

const CssStyleSheetData *StyleEngine::get_user_agent_sheet_for_test(bool p_quirks) {
	return shared_ua_sheet(p_quirks);
}

bool StyleEngine::user_agent_snapshot_loaded_for_test() {
	shared_ua_sheet(false);
	MutexLock index_lock(ua_index_mutex);
	MutexLock lock(ua_sheet_mutex);
	return ua_snapshot_loaded[0];
}

Vector<uint8_t> StyleEngine::get_user_agent_snapshot_for_test() {
	Vector<uint8_t> bytes;
	bytes.resize(css_ua_snapshot_size);
	if (css_ua_snapshot_size) {
		memcpy(bytes.ptrw(), css_ua_snapshot_data, css_ua_snapshot_size);
	}
	return bytes;
}

Vector<uint8_t> StyleEngine::get_user_agent_snapshot_stamp_for_test() {
	Vector<uint8_t> bytes;
	bytes.resize(sizeof(css_ua_sources_hash));
	memcpy(bytes.ptrw(), css_ua_sources_hash, sizeof(css_ua_sources_hash));
	return bytes;
}

String StyleEngine::get_user_agent_source_for_test(bool p_quirks) {
	return ua_sheet_source(p_quirks);
}

// A snapshot of the sheets as they parse now, whatever is embedded: what style/ua_snapshot.bin should hold.
Vector<uint8_t> StyleEngine::build_user_agent_snapshot_for_test() {
	CssStyleSheetData standard, quirks;
	css_parse_stylesheet(ua_sheet_source(false), standard);
	css_parse_stylesheet(ua_sheet_source(true), quirks);
	Impl::UaIndex *standard_index = Impl::build_ua_index_of(false, &standard, nullptr);
	Impl::UaIndex *quirks_index = Impl::build_ua_index_of(true, &standard, &quirks);
	Vector<uint8_t> bytes;
	if (standard_index && quirks_index) {
		UaSnapshot::write(standard, quirks, *standard_index, *quirks_index, css_ua_sources_hash, bytes);
	}
	if (standard_index) {
		memdelete(standard_index);
	}
	if (quirks_index) {
		memdelete(quirks_index);
	}
	return bytes;
}

const void *StyleEngine::get_shared_user_agent_index_for_test(bool p_quirks) {
	return Impl::shared_ua_index(p_quirks);
}

void StyleEngine::prepare_shared_user_agent_values_for_test(bool p_quirks) {
	Impl::shared_ua_index(p_quirks);
	Impl::prepare_ua_values(p_quirks);
}

void StyleEngine::release_thread_scratch_for_test() {
	style_scratch_release();
}

void StyleEngine::set_user_agent_snapshot_disabled_for_test(bool p_disabled) {
	MutexLock lock(ua_sheet_mutex);
	ua_snapshot_disabled = p_disabled;
}

void StyleEngine::release_shared_sheets() {
	style_scratch_release(); // this thread's scratch styles hold names too
	{
		MutexLock lock(shared_index_mutex); // (they read the user-agent index: they go before it)
		for (Impl::SharedIndex *shared : shared_indexes) {
			Impl::release_shared_index(shared);
		}
		shared_indexes.clear();
	}
	MutexLock index_lock(ua_index_mutex); // (the indexes point into the sheets: they go first)
	for (int i = 0; i < 2; i++) {
		if (ua_index_shared[i]) {
			memdelete(ua_index_shared[i]);
			ua_index_shared[i] = nullptr;
		}
		ua_index_built[i] = false;
	}
	MutexLock lock(ua_sheet_mutex);
	for (int i = 0; i < 2; i++) {
		if (ua_snapshot_index[i]) {
			memdelete(ua_snapshot_index[i]);
			ua_snapshot_index[i] = nullptr;
		}
		ua_snapshot_loaded[i] = false;
		ua_snapshot_standard = nullptr;
		if (ua_sheet_shared[i]) {
			memdelete(ua_sheet_shared[i]);
			ua_sheet_shared[i] = nullptr;
		}
	}
}

// Which custom properties a declaration or an element reads, as a small bloom: one bit of seven for a name (a property that moves sets its
// bit, and an element whose bits do not meet it cannot be reading it), and the eighth for "any": a declaration of a custom property of its
// own, a name that is not spelled out, env(). 0 on an element: it reads none. (A runtime value of a theme or one rule edit then restyles the
// elements that read what moved, not every element that reads some custom property, task 688.)
static uint16_t var_names_bloom(const CssTokenList &p_tokens) {
	uint16_t bloom = 0;
	for (int i = 0; i < p_tokens.size(); i++) {
		const CssToken &t = p_tokens[i];
		if (t.type != CSS_TOKEN_FUNCTION) {
			continue;
		}
		if (css_ascii_eq(t.value, "var")) {
			int j = i + 1;
			while (j < p_tokens.size() && p_tokens[j].type == CSS_TOKEN_WHITESPACE) {
				j++;
			}
			if (j < p_tokens.size() && p_tokens[j].type == CSS_TOKEN_IDENT && p_tokens[j].value.begins_with("--")) {
				bloom |= custom_name_bit(p_tokens[j].value);
			} else {
				bloom |= 0x7FFF;
			}
		} else if (css_ascii_eq(t.value, "env")) {
			bloom |= CUSTOMS_ANY;
		}
	}
	return bloom != 0 ? bloom : CUSTOMS_ANY;
}

// Whether a transition or an animation gives an element a custom property of its own (its map is then not what it inherits).
static bool element_animates_customs(const ElementAnim *p_ea) {
	return p_ea && (!p_ea->custom_applied.is_empty() || !p_ea->base_custom.is_empty() || !p_ea->custom_values.is_empty());
}

static bool custom_tokens_equal(const CssTokenList &a, const CssTokenList &b) {
	if (a.size() != b.size()) {
		return false;
	}
	for (int i = 0; i < a.size(); i++) {
		if (a[i].type != b[i].type || a[i].number != b[i].number || a[i].value != b[i].value) {
			return false;
		}
	}
	return true;
}

// The bits of the custom properties whose value differs between two maps (a name in one only counts). A --shader-* name that differs also
// sets CUSTOMS_ANY: a uniform of a shader on an element below reads it without a var() (task 771), so nothing may skip the elements under it.
// Two maps over parents: the names they hold themselves are compared, and for the rest what their parents say (one answer for the pair of
// parents, whatever number of elements ask: a superset, as it also counts the names the maps hold themselves).
static uint16_t custom_map_changes(const Ref<CustomPropertyMap> &p_old, const Ref<CustomPropertyMap> &p_new, StyleEngine::Impl::CustomChangesMemo &r_memo) {
	if (p_old == p_new) {
		return 0;
	}
	uint16_t bloom = 0;
	const auto note = [&](const StringName &p_name) {
		const String name = p_name;
		bloom |= custom_name_bit(name);
		if (name.begins_with("--shader-")) {
			bloom |= CUSTOMS_ANY;
		}
	};
	const auto compare = [&](const StringName &p_name) {
		const CssTokenList *was = p_old->get(p_name);
		const CssTokenList *now = p_new->get(p_name);
		if (!was != !now || (was && !custom_tokens_equal(*was, *now))) {
			note(p_name);
		}
	};
	if (p_old.is_valid() && p_new.is_valid() && p_old->parent.is_valid() && p_new->parent.is_valid()) {
		if (r_memo.from != p_old->parent || r_memo.to != p_new->parent) {
			const Ref<CustomPropertyMap> from = p_old->parent;
			const Ref<CustomPropertyMap> to = p_new->parent;
			const uint16_t parents = custom_map_changes(from, to, r_memo);
			r_memo.from = from;
			r_memo.to = to;
			r_memo.bloom = parents;
		}
		bloom = r_memo.bloom;
		for (const KeyValue<StringName, CssTokenList> &kv : p_old->values) {
			compare(kv.key);
		}
		for (const KeyValue<StringName, CssTokenList> &kv : p_new->values) {
			compare(kv.key);
		}
		for (const StringName &n : p_old->hidden) {
			compare(n);
		}
		for (const StringName &n : p_new->hidden) {
			compare(n);
		}
		return bloom;
	}
	if (p_old.is_valid()) {
		p_old->for_each([&](const StringName &p_name, const CssTokenList &p_value) {
			const CssTokenList *other = p_new.is_valid() ? p_new->get(p_name) : nullptr;
			if (!other || !custom_tokens_equal(p_value, *other)) {
				note(p_name);
			}
		});
	}
	if (p_new.is_valid()) {
		p_new->for_each([&](const StringName &p_name, const CssTokenList &) {
			if (!p_old.is_valid() || !p_old->has(p_name)) {
				note(p_name);
			}
		});
	}
	return bloom;
}

void StyleEngine::Impl::expand_declaration(const CssDeclaration &d, int p_index, const String *p_base, LocalVector<ExpandedDecl> &r_out, bool p_validated) {
	ExpandedDecl e;
	e.important = d.important;
	e.decl_index = p_index;
	e.base_path = p_base;
	e.uses_cq = tokens_use_cq_units(d.value);
	{
		int which = -1;
		e.revert_layer = is_css_wide(d.value.ptr(), d.value.size(), &which) && which == 4;
	}
	if (e.uses_cq) {
		has_cq_units = true;
	}
	String name = d.name;
	if (name.begins_with("--")) {
		if (e.uses_cq) {
			custom_cq = true;
		}
		e.prop = CSS_PROP_CUSTOM;
		e.custom = d.name;
		e.value = d.value;
		e.has_var = css_has_var_function(d.value); // (sibling-index() stays as written in a custom property: the property that reads it counts)
		e.var_names = e.has_var ? var_names_bloom(d.value) : 0;
		e.seq = next_seq++;
		r_out.push_back(e);
		return;
	}
	CssProp p = css_property_from_name(d.name);
	if (p == CSS_PROP_INVALID || d.value.is_empty()) {
		return;
	}
	e.tree_counts = css_tree_functions(d.value);
	bool has_var = css_has_var(d.value);
	// A value with sibling-index() or sibling-count() and no var() is checked now, as the number 1 (Blink drops `width: sibling-index()`
	// when it is read, and the declaration before it applies); the numbers are put in for each element when its style is made.
	const bool var_free = !css_has_var_function(d.value);
	CssTokenList counted;
	const CssTokenList *check_value = &d.value;
	if (e.tree_counts != 0 && var_free && !p_validated) {
		if (!css_replace_tree_functions(d.value.ptr(), d.value.size(), 1, 1, counted)) {
			return;
		}
		check_value = &counted;
	}
	bool wide = is_css_wide(d.value.ptr(), d.value.size());
	if (p_validated && !css_is_shorthand(p)) {
		e.prop = p; // (no scratch style to apply it to: the caller did)
		e.value = d.value;
		e.has_var = has_var;
		e.var_names = has_var ? var_names_bloom(d.value) : 0;
		e.seq = next_seq++;
		r_out.push_back(e);
		return;
	}
	// (One style for every declaration: a fresh 6 KB one each cost more than the check. What a value is checked against does not
	// depend on what an earlier declaration left in it.)
	ComputedStyle &scratch = style_scratch().expand_scratch;
	StyleContext ctx = make_context(scratch, nullptr, nullptr, INVALID_NODE);
	ctx.base_path = p_base;
	if (!css_is_shorthand(p)) {
		if (var_free && !wide && !css_apply_longhand(p, check_value->ptr(), check_value->size(), ctx)) {
			return;
		}
		e.prop = p;
		e.value = d.value;
		e.has_var = has_var;
		e.var_names = has_var ? var_names_bloom(d.value) : 0;
		e.seq = next_seq++;
		r_out.push_back(e);
		return;
	}
	const CssPropertyInfo &info = css_property_table[p];
	if (has_var) {
		if (var_free && !p_validated) {
			Vector<LonghandValue> checked;
			if (!css_expand_shorthand(p, *check_value, ctx, checked)) {
				return;
			}
			for (const LonghandValue &lv : checked) {
				ctx.style = &style_scratch().expand_scratch_part;
				if (!is_css_wide(lv.value.ptr(), lv.value.size()) && !css_apply_longhand(lv.prop, lv.value.ptr(), lv.value.size(), ctx)) {
					return;
				}
			}
		}
		e.prop = p;
		e.value = d.value;
		e.has_var = true;
		e.var_names = var_names_bloom(d.value);
		e.seq = next_seq++;
		r_out.push_back(e);
		return;
	}
	e.seq = next_seq++;
	if (wide) {
		for (int i = 0; i < info.longhand_count; i++) {
			ExpandedDecl l = e;
			l.prop = css_shorthand_longhands[info.longhand_start + i];
			l.value = d.value;
			r_out.push_back(l);
		}
		return;
	}
	Vector<LonghandValue> parts;
	if (!css_expand_shorthand(p, d.value, ctx, parts)) {
		return;
	}
	for (const LonghandValue &lv : parts) {
		if (p_validated) {
			break;
		}
		ctx.style = &style_scratch().expand_scratch_part;
		if (!is_css_wide(lv.value.ptr(), lv.value.size()) && !css_apply_longhand(lv.prop, lv.value.ptr(), lv.value.size(), ctx)) {
			return;
		}
	}
	for (const LonghandValue &lv : parts) {
		ExpandedDecl l = e;
		l.prop = lv.prop;
		l.value = lv.value;
		r_out.push_back(l);
	}
}

namespace {

// One rule's expansion as the first view that needed it made it: sequence numbers count from the rule's own first (rebased when
// another view takes it).
struct SharedExpansion {
	LocalVector<ExpandedDecl> decls;
	uint32_t seq_count = 0;
	bool has_cq_units = false;
	bool custom_cq = false;
};

struct SharedSheetExpansions {
	uint64_t revision = 0;
	bool quirks = false; // whether the values were checked as in quirks mode (which takes unitless lengths)
	HashMap<int, SharedExpansion> rules;
};

Mutex shared_expansion_mutex;
HashMap<const CssStyleSheetData *, SharedSheetExpansions> shared_expansions;
const int MAX_SHARED_EXPANSION_SHEETS = 512;
SafeNumeric<uint64_t> shared_expansion_hits;

} // namespace

uint64_t StyleEngine::get_shared_expansion_hits_for_test() {
	return shared_expansion_hits.get();
}

uint32_t StyleEngine::get_index_build_count_for_test() const {
	return impl->index_builds;
}

void StyleEngine::forget_sheet_expansions(const CssStyleSheetData *p_sheet) {
	{
		MutexLock lock(shared_expansion_mutex);
		shared_expansions.erase(p_sheet);
	}
	// The indexes made of the sheet go with it (a view that still reads one keeps it alive, and is rebuilt before it reads it again).
	MutexLock lock(shared_index_mutex);
	for (uint32_t i = 0; i < shared_indexes.size();) {
		bool uses = false;
		for (const Impl::SharedIndex::KeySheet &k : shared_indexes[i]->key) {
			uses = uses || k.sheet == p_sheet;
		}
		if (uses) {
			Impl::release_shared_index(shared_indexes[i]);
			shared_indexes.remove_at_unordered(i);
		} else {
			i++;
		}
	}
}

uint64_t StyleEngine::get_shared_index_hits_for_test() {
	return shared_index_hits.get();
}

uint32_t StyleEngine::get_shared_index_count_for_test() {
	MutexLock lock(shared_index_mutex);
	return shared_indexes.size();
}

uint32_t StyleEngine::get_index_builds_for_test() const {
	return impl->index_builds;
}

uint64_t StyleEngine::get_shared_index_builds_for_test() {
	return shared_index_builds.get();
}

const void *StyleEngine::get_shared_index_for_test() {
	impl->ensure_index();
	return impl->shared_index;
}

void StyleEngine::set_author_index_shared_for_test(bool p_shared) {
	if (impl->share_author_index != p_shared) {
		impl->share_author_index = p_shared;
		impl->index_valid = false;
		impl->style_serial++;
	}
}

bool StyleEngine::Impl::load_shared_expansion(const CssStyleSheetData *p_sheet, int p_rule, LocalVector<ExpandedDecl> &r_out) {
	MutexLock lock(shared_expansion_mutex);
	HashMap<const CssStyleSheetData *, SharedSheetExpansions>::Iterator sheet = shared_expansions.find(p_sheet);
	if (!sheet || sheet->value.revision != p_sheet->revision || sheet->value.quirks != quirks_mode) {
		return false;
	}
	HashMap<int, SharedExpansion>::Iterator rule = sheet->value.rules.find(p_rule);
	if (!rule) {
		return false;
	}
	shared_expansion_hits.increment();
	const SharedExpansion &e = rule->value;
	r_out.reserve(r_out.size() + e.decls.size());
	for (const ExpandedDecl &d : e.decls) {
		ExpandedDecl copy = d;
		copy.seq = next_seq + d.seq;
		r_out.push_back(copy);
	}
	next_seq += e.seq_count;
	has_cq_units = has_cq_units || e.has_cq_units;
	custom_cq = custom_cq || e.custom_cq;
	return true;
}

void StyleEngine::Impl::store_shared_expansion(const CssStyleSheetData *p_sheet, int p_rule, const LocalVector<ExpandedDecl> &p_decls, uint32_t p_seq_start, bool p_has_cq_units, bool p_custom_cq) {
	MutexLock lock(shared_expansion_mutex);
	if (shared_expansions.size() >= MAX_SHARED_EXPANSION_SHEETS && !shared_expansions.has(p_sheet)) {
		shared_expansions.clear(); // (sheets that came and went: what is still in use is made again)
	}
	SharedSheetExpansions &sheet = shared_expansions[p_sheet];
	if (sheet.revision != p_sheet->revision || sheet.quirks != quirks_mode) {
		sheet.rules.clear();
		sheet.revision = p_sheet->revision;
		sheet.quirks = quirks_mode;
	}
	SharedExpansion &e = sheet.rules[p_rule];
	e.decls.clear();
	for (const ExpandedDecl &d : p_decls) {
		ExpandedDecl copy = d;
		copy.seq = d.seq - p_seq_start;
		e.decls.push_back(copy);
	}
	e.seq_count = next_seq - p_seq_start;
	e.has_cq_units = p_has_cq_units;
	e.custom_cq = p_custom_cq;
}

void StyleEngine::Impl::add_style_rule(const CssStyleSheetData *p_sheet, int p_rule, CascadeOrigin p_origin) {
	const CssRule &rule = p_sheet->rules[p_rule];
	if (rule.selectors.selectors.is_empty()) {
		return;
	}
	DeclSet set;
	set.sheet = p_sheet;
	set.rule_index = p_rule;
	set.origin = p_origin;
	set.container_conds = container_stack;
	set.layer = current_layer;
	set.scope_conds = scope_stack;
	set.starting = starting_depth > 0;
	set.confine_tag = current_confine;
	has_starting_rules = has_starting_rules || set.starting;
	const String *base = building_ua_index ? nullptr : (p_sheet->source_path.is_empty() ? &base_path : &p_sheet->source_path); // (the shared user-agent index outlives the view whose address it would hold)
	const bool ua_checked = building_ua_index || is_shared_ua_sheet(p_sheet); // the built-in sheets hold valid declarations only (a test says so)
	has_author_starting_rules = has_author_starting_rules || (set.starting && !ua_checked);
	// What a rule's declarations expand to does not depend on the view when the sheet is a file (its url()s resolve against its own
	// path), so every view that links the same file shares one expansion instead of checking each value again.
	const bool shareable = !building_ua_index && !ua_checked && p_sheet->revision != 0 && !p_sheet->source_path.is_empty();
	if (shareable && load_shared_expansion(p_sheet, p_rule, set.decls)) {
		// (its sequence numbers, its container unit flags and its place in the count are in)
	} else {
		const uint32_t seq_start = next_seq;
		const bool had_cq_units = has_cq_units, had_custom_cq = custom_cq;
		has_cq_units = false;
		custom_cq = false;
		const uint32_t reads_before = css_viewport_read_count();
		for (int i = 0; i < rule.declarations.size(); i++) {
			expand_declaration(rule.declarations[i], i, base, set.decls, ua_checked);
		}
		validation_viewport_reads += css_viewport_read_count() - reads_before;
		if (shareable) {
			store_shared_expansion(p_sheet, p_rule, set.decls, seq_start, has_cq_units, custom_cq);
		}
		has_cq_units = has_cq_units || had_cq_units;
		custom_cq = custom_cq || had_custom_cq;
	}
	for (const ExpandedDecl &d : set.decls) {
		if (!d.important || d.prop >= CSS_PROP_COUNT) {
			continue;
		}
		const CssPropertyInfo &info = css_property_table[d.prop];
		for (int i = 0; i < (d.prop < CSS_PROP_LONGHAND_COUNT ? 1 : info.longhand_count); i++) {
			const CssProp l = d.prop < CSS_PROP_LONGHAND_COUNT ? (CssProp)d.prop : (CssProp)css_shorthand_longhands[info.longhand_start + i];
			important_props[l] = true;
			important_logical = important_logical || css_logical_to_physical(l, false, 0) != l;
		}
	}
	if (set.decls.is_empty()) {
		// Nothing to cascade, but the styles inspector still lists the rule on the elements it matches.
		if (!set.starting) {
			const int empty_index = ix.rules.empty_sets.size();
			ix.rules.empty_sets.push_back(set);
			for (const Selector &sel : rule.selectors.selectors) {
				if (sel.compounds.is_empty()) {
					continue;
				}
				IndexedSelector is;
				is.selector = &sel;
				is.set = empty_index;
				is.specificity = sel.specificity;
				is.pseudo = sel.pseudo_element;
				ix.rules.empty_selectors.push_back(is);
			}
		}
		return;
	}
	bool rule_styles_elements = false;
	for (const Selector &sel : rule.selectors.selectors) {
		rule_styles_elements = rule_styles_elements || (!sel.compounds.is_empty() && sel.pseudo_element == PSEUDO_ELEMENT_NONE);
	}
	for (const ExpandedDecl &d : set.decls) {
		if (rule_styles_elements) {
			for (const CssToken &t : d.value) {
				if (t.type == CSS_TOKEN_FUNCTION && css_ascii_eq(t.value, "attr")) {
					has_attr_function = true;
				}
			}
		}
		if (d.prop >= CSS_PROP_COUNT || css_is_inherited((CssProp)d.prop)) {
			continue;
		}
		for (const CssToken &t : d.value) {
			if (t.type == CSS_TOKEN_IDENT && css_ascii_eq(t.value, "inherit")) {
				switch (d.prop) {
					case CSS_PROP_VERTICAL_ALIGN:
						inherit_known |= INHERIT_VERTICAL_ALIGN;
						break;
					case CSS_PROP_TEXT_OVERFLOW:
						inherit_known |= INHERIT_TEXT_OVERFLOW;
						break;
					case CSS_PROP_OVERFLOW_X:
					case CSS_PROP_OVERFLOW_Y:
						inherit_known |= INHERIT_OVERFLOW;
						break;
					case CSS_PROP_SCROLLBAR_WIDTH:
						inherit_known |= INHERIT_SCROLLBAR_WIDTH;
						break;
					case CSS_PROP_SCROLLBAR_COLOR:
						inherit_known |= INHERIT_SCROLLBAR_COLOR;
						break;
					default:
						has_inherit_keyword = true;
						break;
				}
			}
		}
	}
	int set_index = ix.rules.sets.size();
	ix.rules.sets.push_back(set);
	for (const Selector &sel : rule.selectors.selectors) {
		if (sel.compounds.is_empty()) {
			continue;
		}
		IndexedSelector is;
		is.selector = &sel;
		is.set = set_index;
		is.specificity = sel.specificity;
		is.pseudo = sel.pseudo_element;
		for (const CompoundSelector &cs : sel.compounds) {
			for (const SimpleSelector &ss : cs.simple) {
				if (ss.type == SEL_PSEUDO_CLASS) {
					if (ss.pseudo == PSEUDO_NATIVE) {
						is.native_mask |= 1;
					} else if (ss.pseudo == PSEUDO_NATIVE_AUTO) {
						is.native_mask |= 2;
					} else if (ss.pseudo == PSEUDO_NATIVE_BASE) {
						is.native_mask |= 4;
					} else if (ss.pseudo == PSEUDO_THEMED) {
						is.native_mask |= 8;
					} else if (ss.pseudo == PSEUDO_VERTICAL) {
						is.native_mask |= 16;
					} else if (ss.pseudo == PSEUDO_VERTICAL_LR) {
						is.native_mask |= 32;
					} else if (ss.pseudo == PSEUDO_DARK) {
						is.native_mask |= 64;
					}
				}
			}
		}
		const CompoundSelector &subject = sel.compounds.back();
		for (const SimpleSelector &ss : subject.simple) {
			if (is.pseudo == PSEUDO_ELEMENT_NONE && ss.type == SEL_PSEUDO_ELEMENT) {
				is.pseudo = ss.pseudo_element;
			}
		}
		if (is.pseudo != PSEUDO_ELEMENT_NONE) {
			has_pseudo_rules[is.pseudo] = true;
			if (!container_stack.is_empty()) {
				has_container_pseudo_rules = true;
			}
		}
		// Ancestor hashes: required ids/classes/tags of compounds reached through descendant/child combinators.
		int i = sel.compounds.subject_start();
		while (i > 0 && is.hash_count < 4 && (sel.compounds.parts[i].combinator == COMBINATOR_DESCENDANT || sel.compounds.parts[i].combinator == COMBINATOR_CHILD)) {
			const int ancestor_start = sel.compounds.prev_start(i);
			const CompoundSelector ancestor_cs = sel.compounds.at_start(ancestor_start);
			for (int pass = 0; pass < 3 && is.hash_count < 4; pass++) {
				for (const SimpleSelector &ss : ancestor_cs.simple) {
					if (is.hash_count >= 4) {
						break;
					}
					if (pass == 0 && ss.type == SEL_ID) {
						is.hashes[is.hash_count++] = hash_id(quirk_name(ss.name));
					} else if (pass == 1 && ss.type == SEL_CLASS) {
						is.hashes[is.hash_count++] = hash_class(quirk_name(ss.name));
					} else if (pass == 2 && ss.type == SEL_TYPE) {
						is.hashes[is.hash_count++] = hash_tag(ss.name);
					}
				}
			}
			i = ancestor_start;
		}
		for (int c = sel.compounds.next_start(0); c < sel.compounds.parts.size(); c = sel.compounds.next_start(c)) { // every compound after the first
			if (sel.compounds.parts[c].combinator == COMBINATOR_DESCENDANT || sel.compounds.parts[c].combinator == COMBINATOR_CHILD) {
				has_ancestor_deps = true;
			}
		}
		if (selector_reads_from_end(sel)) {
			has_structural_from_end = true;
		}
		fp_collect_selector(sel);
		register_invalidation(sel);
		register_has_selector(sel, 0);
		// Bucket by the subject's most selective simple selector.
		int idx = ix.rules.selectors.size();
		ix.rules.selectors.push_back(is);
		const SimpleSelector *key_id = nullptr, *key_class = nullptr, *key_tag = nullptr;
		for (const SimpleSelector &ss : subject.simple) {
			if (ss.type == SEL_ID && !key_id) {
				key_id = &ss;
			} else if (ss.type == SEL_CLASS && !key_class) {
				key_class = &ss;
			} else if (ss.type == SEL_TYPE && !key_tag) {
				key_tag = &ss;
			}
		}
		if (is.pseudo != PSEUDO_ELEMENT_NONE) {
			ix.rules.pseudo_selectors[is.pseudo].push_back(idx);
		} else if (key_tag && String(key_tag->name).begins_with("-godot-pe-")) {
			ix.rules.by_tag[key_tag->name].push_back(idx); // a part of a control (Node::internal) is looked up by its tag only, whatever else the selector says of it
		} else if (key_id) {
			ix.rules.by_id[quirk_name(key_id->name)].push_back(idx);
		} else if (key_class) {
			ix.rules.by_class[quirk_name(key_class->name)].push_back(idx);
		} else if (key_tag) {
			ix.rules.by_tag[key_tag->name].push_back(idx);
		} else {
			ix.rules.universal.push_back(idx);
		}
	}
}

// ---- Selector invalidation ----

static uint32_t invalidation_state_bits(PseudoClass p_pseudo) {
	switch (p_pseudo) {
		case PSEUDO_HOVER:
			return STATE_HOVER;
		case PSEUDO_ACTIVE:
			return STATE_ACTIVE;
		case PSEUDO_FOCUS:
			return STATE_FOCUS;
		case PSEUDO_FOCUS_VISIBLE:
			return STATE_FOCUS_VISIBLE;
		case PSEUDO_FOCUS_WITHIN:
			return STATE_FOCUS_WITHIN;
		case PSEUDO_CHECKED:
			return STATE_CHECKED;
		case PSEUDO_DISABLED:
		case PSEUDO_ENABLED:
			return STATE_DISABLED;
		case PSEUDO_TARGET:
			return STATE_TARGET;
		case PSEUDO_GAMEPAD:
			return STATE_GAMEPAD;
		case PSEUDO_OPEN:
			return STATE_OPEN;
		case PSEUDO_POPOVER_OPEN:
			return STATE_POPOVER_OPEN;
		case PSEUDO_TOP_LAYER:
			return STATE_TOP_LAYER;
		case PSEUDO_VALID:
		case PSEUDO_INVALID:
			return STATE_INVALID;
		case PSEUDO_USER_INVALID:
			return STATE_USER_INVALID;
		case PSEUDO_USER_VALID:
			return STATE_USER_VALID;
		case PSEUDO_IN_RANGE:
		case PSEUDO_OUT_OF_RANGE:
			return STATE_OUT_OF_RANGE;
		case PSEUDO_INDETERMINATE:
			return STATE_INDETERMINATE;
		case PSEUDO_SELECTED:
			return STATE_SELECTED;
		case PSEUDO_DRAGGING:
			return STATE_DRAGGING;
		case PSEUDO_DROP_TARGET:
			return STATE_DROP_TARGET;
		case PSEUDO_DRAG_IMAGE:
			return STATE_DRAG_IMAGE;
		case PSEUDO_MODAL:
			return STATE_MODAL;
		case PSEUDO_HOLDING:
			return STATE_HOLDING;
		default:
			return 0;
	}
}

// ---- What a selector reads of its subject (StyleEngine::Impl::StyleReads) ----

static StringName reads_name(bool p_quirks, const StringName &p_name) {
	return p_quirks ? StringName(String(p_name).to_lower()) : p_name;
}

static void collect_simple_reads(const SimpleSelector &p_simple, const StyleEngine::Impl::ReadKey &p_key, StyleEngine::Impl::StyleReads &r_reads) {
	if (p_simple.type == SEL_ATTRIBUTE) {
		StyleEngine::Impl::ReadKey k = p_key;
		k.bits = 0;
		LocalVector<StyleEngine::Impl::ReadKey> &list = r_reads.attrs[StringName(String(p_simple.name).to_lower())];
		for (const StyleEngine::Impl::ReadKey &have : list) {
			if (have.type == k.type && have.name == k.name) {
				return;
			}
		}
		list.push_back(k);
		return;
	}
	if (p_simple.type != SEL_PSEUDO_CLASS) {
		return;
	}
	const uint32_t bits = invalidation_state_bits(p_simple.pseudo);
	if (bits) {
		bool found = false;
		for (StyleEngine::Impl::ReadKey &have : r_reads.states) {
			if (have.type == p_key.type && have.name == p_key.name) {
				have.bits |= bits;
				found = true;
				break;
			}
		}
		if (!found) {
			StyleEngine::Impl::ReadKey k = p_key;
			k.bits = bits;
			r_reads.states.push_back(k);
		}
	}
	if (p_simple.argument()) {
		// What an argument reads (a state, an attribute, in any of its compounds) it reads somewhere around this element: any element can be it.
		const StyleEngine::Impl::ReadKey any;
		for (const Selector &inner : p_simple.argument()->selectors) {
			for (const CompoundSelector &c : inner.compounds) {
				for (const SimpleSelector &ss : c.simple) {
					collect_simple_reads(ss, any, r_reads);
				}
			}
		}
	}
}

// The ids, classes or tags a compound requires of its element: one (its id, else class, else tag), or the alternatives of an :is() or :where()
// it holds whose every alternative has one; none (empty, p_universal set) when the compound can match an element of any kind.
static void compound_read_keys(const CompoundSelector &p_compound, bool p_quirks, LocalVector<StyleEngine::Impl::ReadKey> &r_keys, bool &r_universal, int p_depth = 0) {
	const SimpleSelector *key_id = nullptr, *key_class = nullptr, *key_tag = nullptr;
	for (const SimpleSelector &ss : p_compound.simple) {
		if (ss.type == SEL_ID && !key_id) {
			key_id = &ss;
		} else if (ss.type == SEL_CLASS && !key_class) {
			key_class = &ss;
		} else if (ss.type == SEL_TYPE && !key_tag) {
			key_tag = &ss;
		}
	}
	const SimpleSelector *key = key_id ? key_id : (key_class ? key_class : key_tag);
	if (key) {
		StyleEngine::Impl::ReadKey k;
		k.type = key->type;
		k.name = key->type == SEL_TYPE ? key->name : reads_name(p_quirks, key->name);
		r_keys.push_back(k);
		return;
	}
	if (p_depth < 3) {
		for (const SimpleSelector &ss : p_compound.simple) {
			if (ss.type == SEL_PSEUDO_CLASS && (ss.pseudo == PSEUDO_IS || ss.pseudo == PSEUDO_WHERE) && ss.argument() && !ss.argument()->selectors.is_empty()) {
				LocalVector<StyleEngine::Impl::ReadKey> alternatives;
				bool any_universal = false;
				for (const Selector &inner : ss.argument()->selectors) {
					if (inner.compounds.size() != 1) {
						any_universal = true;
						break;
					}
					compound_read_keys(inner.compounds[0], p_quirks, alternatives, any_universal, p_depth + 1);
					if (any_universal) {
						break;
					}
				}
				if (!any_universal) {
					for (const StyleEngine::Impl::ReadKey &k : alternatives) {
						r_keys.push_back(k);
					}
					return;
				}
			}
		}
	}
	r_universal = true;
}

// The states and attribute names the subject of p_selector names, with the id, class or tag it requires.
static void collect_style_reads(const Selector &p_selector, bool p_quirks, StyleEngine::Impl::StyleReads &r_reads) {
	if (p_selector.compounds.is_empty()) {
		return;
	}
	const CompoundSelector &subject = p_selector.compounds.back();
	LocalVector<StyleEngine::Impl::ReadKey> keys;
	bool universal = false;
	compound_read_keys(subject, p_quirks, keys, universal);
	if (universal || keys.is_empty()) {
		keys.clear();
		keys.push_back(StyleEngine::Impl::ReadKey());
	}
	for (const StyleEngine::Impl::ReadKey &read_key : keys) {
		for (const SimpleSelector &ss : subject.simple) {
			collect_simple_reads(ss, read_key, r_reads);
		}
	}
}

// The state bits of an :is(), :where() or :not() whose arguments are nothing but state pseudo-classes (`:is(:hover, :focus)`), which a flip of
// one of them decides for the element itself; 0 for any other pseudo-class.
static uint32_t state_only_argument_bits(const SimpleSelector &p_simple) {
	if (p_simple.type != SEL_PSEUDO_CLASS || !p_simple.argument() || (p_simple.pseudo != PSEUDO_IS && p_simple.pseudo != PSEUDO_WHERE && p_simple.pseudo != PSEUDO_NOT)) {
		return 0;
	}
	uint32_t bits = 0;
	for (const Selector &inner : p_simple.argument()->selectors) {
		if (inner.compounds.size() != 1 || inner.compounds[0].simple.is_empty()) {
			return 0;
		}
		for (const SimpleSelector &ss : inner.compounds[0].simple) {
			const uint32_t b = ss.type == SEL_PSEUDO_CLASS && !ss.argument() ? invalidation_state_bits(ss.pseudo) : 0;
			if (!b) {
				return 0;
			}
			bits |= b;
		}
	}
	return bits;
}

void StyleEngine::Impl::register_invalidation_all(const Selector &p_selector, uint8_t p_flags, const InvKey *p_key, bool p_state_indexed) {
	for (const CompoundSelector &c : p_selector.compounds) {
		for (const SimpleSelector &ss : c.simple) {
			register_invalidation_simple(ss, p_flags, p_state_indexed, p_key);
		}
	}
}

// Adds one subject to the keys of a name (the same subject once, its flags together).
static void add_inv_key(LocalVector<StyleEngine::Impl::InvKey> &r_keys, const StyleEngine::Impl::InvKey &p_key) {
	for (StyleEngine::Impl::InvKey &k : r_keys) {
		if (k.type == p_key.type && k.name == p_key.name) {
			k.flags |= p_key.flags;
			return;
		}
	}
	r_keys.push_back(p_key);
}

// What a change of a name inside `of S` of :nth-child(n of S) or :nth-last-child(n of S) restyles: the elements that count the matches of S,
// which are after it (nth-child) or before it (nth-last-child) among the siblings.
static uint8_t nth_of_flags(const SimpleSelector &p_simple) {
	if (p_simple.type != SEL_PSEUDO_CLASS || !p_simple.argument()) {
		return 0;
	}
	if (p_simple.pseudo == PSEUDO_NTH_CHILD) {
		return 2; // INV_SIBLINGS
	}
	if (p_simple.pseudo == PSEUDO_NTH_LAST_CHILD) {
		return 8; // INV_PREVIOUS
	}
	return 0;
}

// p_key: what the subject of the selector is and what it can be reached by from here, when the compound this simple selector is in is
// on a path to it that the keys can follow; null when this simple selector reads more than its own element, or the subject has no key.
void StyleEngine::Impl::register_invalidation_simple(const SimpleSelector &p_simple, uint8_t p_flags, bool p_state_indexed, const InvKey *p_key) {
	static const StringName class_name("class"), id_name("id");
	if (building_ua_index) {
		p_key = nullptr; // (the shared user-agent index keeps the flags only, as its snapshot does)
	}
	switch (p_simple.type) {
		case SEL_CLASS:
			if (p_key) {
				InvKey k = *p_key;
				add_inv_key(ix.inv_class_keys[quirk_name(p_simple.name)], k);
				ix.inv_class[p_simple.name] |= 0;
			} else {
				ix.inv_class[p_simple.name] |= p_flags;
				inv_class_union |= p_flags; // (what a document that matches names without regard to case must take from every name)
			}
			break;
		case SEL_ID:
			if (p_key) {
				add_inv_key(ix.inv_id_keys[quirk_name(p_simple.name)], *p_key);
				ix.inv_id[p_simple.name] |= 0;
			} else {
				ix.inv_id[p_simple.name] |= p_flags;
				inv_id_union |= p_flags;
			}
			break;
		case SEL_ATTRIBUTE:
			if (p_simple.name == class_name) {
				inv_class_any |= p_flags;
			} else if (p_simple.name == id_name) {
				inv_id_any |= p_flags;
			} else if (p_key) {
				add_inv_key(ix.inv_attr_keys[p_simple.name], *p_key);
				ix.inv_attr[p_simple.name] |= 0;
			} else {
				ix.inv_attr[p_simple.name] |= p_flags;
			}
			break;
		case SEL_PSEUDO_CLASS: {
			const uint32_t bits = invalidation_state_bits(p_simple.pseudo);
			if (bits && !p_state_indexed) {
				if (p_flags & INV_DESCENDANTS) {
					inv_state_descendants |= bits;
				}
				if (p_flags & INV_SIBLINGS) {
					inv_state_siblings |= bits;
				}
			}
			switch (p_simple.pseudo) {
				case PSEUDO_INERT:
					// Read from the element's ancestors, whatever the compound it is in: the subtree below restyles.
					ix.inv_attr[SNAME("inert")] |= INV_DESCENDANTS;
					inv_state_descendants |= STATE_INERT;
					break;
				case PSEUDO_ACTIVE_VT:
				case PSEUDO_ACTIVE_VT_TYPE:
					inv_state_descendants |= STATE_VT_ACTIVE | STATE_VT_TYPES; // on the root: everything restyles
					break;
				case PSEUDO_DEVICE:
					inv_state_descendants |= STATE_DEVICE_KEYBOARD | STATE_DEVICE_GAMEPAD | STATE_DEVICE_TOUCH | STATE_FAMILY_XBOX | STATE_FAMILY_PLAYSTATION | STATE_FAMILY_SWITCH; // on the root: everything restyles
					break;
				case PSEUDO_CHECKED:
				case PSEUDO_DISABLED:
				case PSEUDO_ENABLED:
				case PSEUDO_REQUIRED:
				case PSEUDO_OPTIONAL:
				case PSEUDO_READ_ONLY:
				case PSEUDO_READ_WRITE:
				case PSEUDO_VALID:
				case PSEUDO_IN_RANGE:
				case PSEUDO_DEFAULT:
				case PSEUDO_INDETERMINATE:
				case PSEUDO_LINK:
				case PSEUDO_VISITED:
				case PSEUDO_PLACEHOLDER_SHOWN:
				case PSEUDO_LANG:
				case PSEUDO_DIR:
					inv_attr_any |= p_flags; // Derived from attributes (checked, disabled, href, placeholder, lang, dir).
					break;
				default:
					break;
			}
			if (p_simple.argument()) {
				// :is(), :where() and :not() with one compound in an argument read the element they are on and no other: the names inside
				// reach the subject as this compound's do.
				const bool own_element = p_simple.pseudo == PSEUDO_IS || p_simple.pseudo == PSEUDO_WHERE || p_simple.pseudo == PSEUDO_NOT;
				// (their states are the compound's own when it took them into its state set: register_invalidation())
				const bool states_indexed = p_state_indexed && state_only_argument_bits(p_simple) != 0;
				const uint8_t counted = nth_of_flags(p_simple);
				for (const Selector &inner : p_simple.argument()->selectors) {
					const bool single = inner.compounds.size() == 1;
					register_invalidation_all(inner, p_flags | counted | (single ? 0 : (INV_DESCENDANTS | INV_SIBLINGS)), own_element && single ? p_key : nullptr, states_indexed);
				}
			}
		} break;
		default:
			break;
	}
}

// Whether any part of the selector, the arguments of its pseudo-classes included, reads the style attribute.
static bool selector_reads_style_attribute(const Selector &p_selector) {
	for (const CompoundSelector &c : p_selector.compounds) {
		for (const SimpleSelector &ss : c.simple) {
			if (ss.type == SEL_ATTRIBUTE && ss.name == SNAME("style")) {
				return true;
			}
			if (ss.argument()) {
				for (const Selector &inner : ss.argument()->selectors) {
					if (selector_reads_style_attribute(inner)) {
						return true;
					}
				}
			}
		}
	}
	return false;
}

void StyleEngine::Impl::register_invalidation(const Selector &p_selector) {
	if (selector_reads_style_attribute(p_selector)) {
		ix.inv_attr[SNAME("style")] |= 0; // the entry alone says that an inline write can change what matches (patch_inline())
	}
	const CompoundArray &compounds = p_selector.compounds;
	const int subject_start = compounds.subject_start();
	const int parts_end = compounds.parts.size();
	uint8_t acc = 0;
	// The subject's id, class or tag, which a name read from another compound is keyed by.
	const SimpleSelector *subject_key = nullptr;
	{
		const SimpleSelector *key_id = nullptr, *key_class = nullptr, *key_tag = nullptr;
		for (const SimpleSelector &ss : compounds.at_start(subject_start).simple) {
			if (ss.type == SEL_ID && !key_id) {
				key_id = &ss;
			} else if (ss.type == SEL_CLASS && !key_class) {
				key_class = &ss;
			} else if (ss.type == SEL_TYPE && !key_tag) {
				key_tag = &ss;
			}
		}
		subject_key = key_id ? key_id : (key_class ? key_class : key_tag);
	}
	if (!building_ua_index) {
		collect_style_reads(p_selector, quirks_mode, ix.reads);
	}
	// The compounds right to left, each named by the index of its first simple selector (walks with prev_start() and next_start()).
	for (int start = subject_start; start >= 0; start = compounds.prev_start(start)) {
		const bool is_subject = start == subject_start;
		const CompoundSelector current = compounds.at_start(start);
		const int after_start = compounds.next_start(start); // the compound after this one; parts_end for the subject
		// Where the subject can be, seen from an element that matches this compound: below it, after it, or below what is after it.
		InvKey inv_key;
		const InvKey *key_ptr = nullptr;
		if (!is_subject && subject_key) {
			enum { AT_SELF,
				BELOW,
				AFTER,
				BELOW_AFTER } at = AT_SELF;
			bool known = true;
			for (int k = after_start; k < parts_end && known; k = compounds.next_start(k)) {
				switch (compounds.parts[k].combinator) {
					case COMBINATOR_DESCENDANT:
					case COMBINATOR_CHILD:
						at = at == AFTER || at == BELOW_AFTER ? BELOW_AFTER : BELOW;
						break;
					case COMBINATOR_NEXT_SIBLING:
					case COMBINATOR_SUBSEQUENT_SIBLING:
						at = at == AT_SELF ? AFTER : at;
						break;
					default:
						known = false;
						break;
				}
			}
			if (known && at != AT_SELF) {
				inv_key.type = subject_key->type;
				inv_key.name = quirk_name(subject_key->name);
				inv_key.flags = at == BELOW ? INV_DESCENDANTS : (at == AFTER ? INV_SIBLINGS : INV_SIBLING_DESCENDANTS);
				key_ptr = &inv_key;
			}
		}
		if (!is_subject) {
			switch (compounds.parts[after_start].combinator) {
				case COMBINATOR_DESCENDANT:
				case COMBINATOR_CHILD:
					acc |= INV_DESCENDANTS;
					break;
				case COMBINATOR_NEXT_SIBLING:
				case COMBINATOR_SUBSEQUENT_SIBLING:
					acc |= INV_SIBLINGS;
					break;
				default:
					break;
			}
		}
		StateInvalidationSet state_set;
		CompoundBuild rest; // what of the compound is no state pseudo-class
		if (!is_subject) {
			// The state pseudo-classes of this compound go into an invalidation set of their own.
			for (const SimpleSelector &ss : current.simple) {
				uint32_t bits = ss.type == SEL_PSEUDO_CLASS && !ss.argument() ? invalidation_state_bits(ss.pseudo) : 0;
				if (!bits) {
					bits = state_only_argument_bits(ss); // :is(:hover, :focus), :not(:hover): the element's own states, as if written on the compound
				}
				if (bits) {
					state_set.bits |= bits;
				} else {
					rest.simple.push_back(ss);
					state_set.compound_empty = false;
				}
			}
			if (!state_set.compound_empty) {
				state_set.compound.compounds.clear();
				state_set.compound.compounds.push_back(rest);
			}
			if (state_set.bits) {
				state_set.flags = acc;
				const SimpleSelector *key = subject_key; // (the same pick as above: id, then class, then tag of the subject)
				if (key) {
					state_set.key_type = key->type;
					state_set.key_name = key->name;
				}
				ix.state_sets.push_back(state_set);
			}
		}
		for (const SimpleSelector &ss : current.simple) {
			if (!is_subject) {
				register_invalidation_simple(ss, acc, state_set.bits != 0, key_ptr);
				if (ss.type == SEL_PSEUDO_CLASS && selector_is_structural_simple(ss)) {
					has_structural_nonsubject = true;
				}
			} else if (ss.type == SEL_PSEUDO_CLASS && ss.argument() && ss.pseudo != PSEUDO_HAS) {
				// The subject's own :not(.a) reads this element only; a complex argument reads its surroundings.
				const uint8_t counted = nth_of_flags(ss);
				for (const Selector &inner : ss.argument()->selectors) {
					if (inner.compounds.size() > 1) {
						register_invalidation_all(inner, INV_DESCENDANTS | INV_SIBLINGS | counted);
						has_structural_nonsubject = has_structural_nonsubject || selector_is_structural(inner);
					} else if (counted) {
						register_invalidation_all(inner, counted); // `:nth-child(2 of .hot)`: a class on a sibling moves the places
					}
				}
			}
		}
	}
}

// ---- :has() invalidation ----

static bool state_set_key_matches(const Node &p_node, SimpleSelectorType p_type, const StringName &p_name, bool p_quirks);

// What one compound of a relative selector reads of its element (and what is nested in its arguments).
static void has_collect_simple(StyleEngine::Impl::HasCompound &r_compound, const SimpleSelector &p_simple);

static void has_collect_nested(StyleEngine::Impl::HasCompound &r_compound, const Selector &p_selector) {
	if (p_selector.compounds.size() > 1) {
		r_compound.wide = true; // :is(.a .b): the elements it reads are not this one.
	}
	for (const CompoundSelector &c : p_selector.compounds) {
		for (const SimpleSelector &ss : c.simple) {
			has_collect_simple(r_compound, ss);
		}
	}
}

static void has_collect_simple(StyleEngine::Impl::HasCompound &r_compound, const SimpleSelector &p_simple) {
	static const StringName class_name("class"), id_name("id");
	switch (p_simple.type) {
		case SEL_CLASS:
			r_compound.classes.insert(p_simple.name);
			break;
		case SEL_ID:
			r_compound.ids.insert(p_simple.name);
			break;
		case SEL_ATTRIBUTE:
			if (p_simple.name == class_name) {
				r_compound.any_class = true;
			} else if (p_simple.name == id_name) {
				r_compound.any_id = true;
			} else {
				r_compound.attrs.insert(p_simple.name);
			}
			break;
		case SEL_PSEUDO_CLASS:
			r_compound.state_bits |= invalidation_state_bits(p_simple.pseudo);
			switch (p_simple.pseudo) {
				case PSEUDO_INERT:
					r_compound.attrs.insert(SNAME("inert"));
					r_compound.state_bits |= STATE_INERT;
					r_compound.wide = true; // Inherited down the tree.
					break;
				case PSEUDO_CHECKED:
				case PSEUDO_DISABLED:
				case PSEUDO_ENABLED:
				case PSEUDO_LINK:
				case PSEUDO_VISITED:
				case PSEUDO_PLACEHOLDER_SHOWN:
					r_compound.any_attr = true;
					break;
				case PSEUDO_LANG:
				case PSEUDO_DIR:
				case PSEUDO_DEVICE:
				case PSEUDO_ACTIVE_VT:
				case PSEUDO_ACTIVE_VT_TYPE:
					r_compound.any_attr = true;
					r_compound.wide = true; // Read from the ancestors.
					break;
				case PSEUDO_FOCUS_WITHIN:
					r_compound.wide = true;
					break;
				case PSEUDO_NTH_CHILD:
				case PSEUDO_NTH_LAST_CHILD:
					if (p_simple.argument()) {
						r_compound.wide = true; // `of S` reads the siblings.
					}
					break;
				default:
					break;
			}
			if (p_simple.argument()) {
				for (const Selector &inner : p_simple.argument()->selectors) {
					has_collect_nested(r_compound, inner);
				}
			}
			break;
		default:
			break;
	}
}

// p_outer_flags: what a change of the :has() result restyles because of where it sits in an enclosing selector.
void StyleEngine::Impl::register_has_selector(const Selector &p_selector, uint8_t p_outer_flags) {
	const CompoundArray &compounds = p_selector.compounds;
	const int subject_start = compounds.subject_start();
	uint8_t acc = 0;
	for (int start = subject_start; start >= 0; start = compounds.prev_start(start)) {
		const bool is_subject = start == subject_start;
		if (!is_subject) {
			switch (compounds.parts[compounds.next_start(start)].combinator) {
				case COMBINATOR_DESCENDANT:
				case COMBINATOR_CHILD:
					acc |= INV_DESCENDANTS;
					break;
				case COMBINATOR_NEXT_SIBLING:
				case COMBINATOR_SUBSEQUENT_SIBLING:
					acc |= INV_SIBLINGS;
					break;
				default:
					break;
			}
		}
		const CompoundSelector compound = compounds.at_start(start);
		const SimpleSelector *key_id = nullptr, *key_class = nullptr, *key_tag = nullptr;
		for (const SimpleSelector &ss : compound.simple) {
			if (ss.type == SEL_ID && !key_id) {
				key_id = &ss;
			} else if (ss.type == SEL_CLASS && !key_class) {
				key_class = &ss;
			} else if (ss.type == SEL_TYPE && !key_tag) {
				key_tag = &ss;
			}
		}
		const SimpleSelector *key = key_id ? key_id : (key_class ? key_class : key_tag);
		for (const SimpleSelector &ss : compound.simple) {
			if (ss.type != SEL_PSEUDO_CLASS || !ss.argument()) {
				continue;
			}
			const uint8_t flags = p_outer_flags | (!is_subject ? acc : 0);
			if (ss.pseudo == PSEUDO_HAS) {
				HasEntry entry;
				entry.flags = flags;
				if (key) {
					entry.key_type = key->type;
					entry.key_name = key->name;
				}
				for (const Selector &relative : ss.argument()->selectors) {
					HasRelative rel;
					for (const CompoundSelector &rc : relative.compounds) {
						HasCompound hc;
						hc.combinator = rc.combinator;
						if (rc.combinator == COMBINATOR_NEXT_SIBLING || rc.combinator == COMBINATOR_SUBSEQUENT_SIBLING) {
							entry.sibling_args = true;
						}
						for (const SimpleSelector &rs : rc.simple) {
							has_collect_simple(hc, rs);
						}
						entry.wide = entry.wide || hc.wide;
						rel.compounds.push_back(hc);
					}
					entry.relatives.push_back(rel);
				}
				ix.has_entries.push_back(entry);
				has_has_selectors = true;
			} else {
				for (const Selector &inner : ss.argument()->selectors) {
					register_has_selector(inner, flags | (inner.compounds.size() > 1 ? (INV_DESCENDANTS | INV_SIBLINGS) : 0));
				}
			}
		}
	}
}

// Work done by the :has() invalidation (anchors looked at, marked, compared), for the tests that hold it linear in the siblings.
static uint64_t g_has_invalidation_steps = 0;

// Marks what a changed :has() result of p_anchor restyles: the anchor, and what the enclosing selector reads from it.
void StyleEngine::Impl::mark_has_anchor(Dom &p_dom, NodeId p_anchor, const HasEntry &p_entry) {
	g_has_invalidation_steps++;
	const Node &an = p_dom.get(p_anchor);
	if (an.type != NODE_ELEMENT || !state_set_key_matches(an, p_entry.key_type, p_entry.key_name, quirks_mode)) {
		return;
	}
	p_dom.mark_dirty(p_anchor, DIRTY_STYLE);
	if (p_entry.flags & INV_DESCENDANTS) {
		p_dom.add_dirty_bits(p_anchor, DIRTY_SUBTREE_STYLE);
	}
	if (p_entry.flags & INV_SIBLINGS) {
		for (NodeId s = p_dom.get(p_anchor).next_sibling; s != INVALID_NODE; s = p_dom.get(s).next_sibling) {
			if (p_dom.get(s).type == NODE_ELEMENT) {
				p_dom.mark_dirty(s, DIRTY_STYLE);
				if (has_ancestor_deps) {
					p_dom.add_dirty_bits(s, DIRTY_SUBTREE_STYLE);
				}
			}
		}
	}
}

static bool has_compound_reads(const StyleEngine::Impl::HasCompound &p_compound, const StyleInvalidation &p_entry, bool p_quirks) {
	switch (p_entry.kind) {
		case INVALIDATE_CLASS:
			return p_compound.any_class || (p_quirks ? !p_compound.classes.is_empty() : p_compound.classes.has(p_entry.name));
		case INVALIDATE_ID:
			return p_compound.any_id || (p_quirks ? !p_compound.ids.is_empty() : p_compound.ids.has(p_entry.name));
		case INVALIDATE_ATTRIBUTE:
			return p_compound.any_attr || p_compound.attrs.has(p_entry.name);
		case INVALIDATE_STATE:
			return (p_compound.state_bits & p_entry.state_bits) != 0;
		case INVALIDATE_TREE:
			return true;
	}
	return false;
}

// One stage of a relative selector's walk back from a change to the anchors that could see it: p_stage names the stage, p_produced holds
// what it has reached in this pass. A node reached before has been carried through the rest of the walk already, and (every walk of a stage
// going the same way: all the earlier siblings, all the ancestors) so has everything beyond it: the walk stops there.
static _FORCE_INLINE_ bool has_produce(HashSet<StyleEngine::Impl::HasKey> &r_produced, uint64_t p_stage, NodeId p_node, LocalVector<NodeId> &r_out) {
	g_has_invalidation_steps++;
	StyleEngine::Impl::HasKey key;
	key.stage = p_stage;
	key.node = p_node;
	if (r_produced.has(key)) {
		return false;
	}
	r_produced.insert(key);
	r_out.push_back(p_node);
	return true;
}

// The elements one combinator reaches backwards from p_from: what could be the element before it in the relative selector.
static void has_step_back(const Dom &p_dom, NodeId p_from, uint8_t p_combinator, uint64_t p_stage, HashSet<StyleEngine::Impl::HasKey> &r_produced, LocalVector<NodeId> &r_out) {
	switch (p_combinator) {
		case COMBINATOR_CHILD: {
			const NodeId parent = p_dom.get(p_from).parent;
			if (parent != INVALID_NODE && p_dom.get(parent).type == NODE_ELEMENT) {
				has_produce(r_produced, p_stage, parent, r_out);
			}
		} break;
		case COMBINATOR_NEXT_SIBLING:
		case COMBINATOR_SUBSEQUENT_SIBLING:
			for (NodeId s = p_dom.get(p_from).prev_sibling; s != INVALID_NODE; s = p_dom.get(s).prev_sibling) {
				if (p_dom.get(s).type == NODE_ELEMENT) {
					if (!has_produce(r_produced, p_stage, s, r_out) || p_combinator == COMBINATOR_NEXT_SIBLING) {
						break;
					}
				}
			}
			break;
		default: // Descendant.
			for (NodeId a = p_dom.get(p_from).parent; a != INVALID_NODE && p_dom.get(a).type == NODE_ELEMENT; a = p_dom.get(a).parent) {
				if (!has_produce(r_produced, p_stage, a, r_out)) {
					break;
				}
			}
			break;
	}
}

// A change at p_entry.node (or, for INVALIDATE_TREE, in its child list): the elements a :has() can see it from.
void StyleEngine::Impl::apply_has_invalidation(Dom &p_dom, const StyleInvalidation &p_entry) {
	const bool tree = p_entry.kind == INVALIDATE_TREE;
	for (uint32_t hi = 0; hi < tix().has_entries.size(); hi++) {
		const HasEntry &h = tix().has_entries[hi];
		for (uint32_t ri = 0; ri < h.relatives.size(); ri++) {
			const HasRelative &rel = h.relatives[ri];
			for (int k = 0; k < (int)rel.compounds.size(); k++) {
				const HasCompound &hc = rel.compounds[k];
				if (!has_compound_reads(hc, p_entry, quirks_mode)) {
					continue;
				}
				// The stages of this chain: 0 is the walk back from the change, then one for each compound before the one that read it.
				const uint64_t chain = ((uint64_t)hi << 24) | ((uint64_t)(ri & 255) << 16) | ((uint64_t)(k & 255) << 8);
				LocalVector<NodeId> frontier;
				if (tree) {
					// An element came or went among the children of the node: it plays this compound, so the elements it could be
					// reached backwards from are the node's children (siblings), the node and its ancestors.
					const NodeId parent = p_entry.node;
					switch (hc.combinator) {
						case COMBINATOR_NEXT_SIBLING:
						case COMBINATOR_SUBSEQUENT_SIBLING: {
							// (Every change among the children of one parent takes the same children: once is enough.)
							StyleEngine::Impl::HasKey done;
							done.stage = chain;
							done.node = parent;
							if (has_tree_done.has(done)) {
								continue;
							}
							has_tree_done.insert(done);
							for (NodeId c = p_dom.get(parent).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
								if (p_dom.get(c).type == NODE_ELEMENT) {
									has_produce(has_produced, chain, c, frontier);
								}
							}
						} break;
						case COMBINATOR_CHILD:
							has_produce(has_produced, chain, parent, frontier);
							break;
						default:
							for (NodeId a = parent; a != INVALID_NODE && p_dom.get(a).type == NODE_ELEMENT; a = p_dom.get(a).parent) {
								if (!has_produce(has_produced, chain, a, frontier)) {
									break;
								}
							}
							break;
					}
				} else {
					has_step_back(p_dom, p_entry.node, hc.combinator, chain, has_produced, frontier);
				}
				for (int i = k - 1; i >= 0; i--) {
					LocalVector<NodeId> next;
					for (NodeId x : frontier) {
						has_step_back(p_dom, x, rel.compounds[i].combinator, chain + (uint64_t)((k - i) & 255), has_produced, next);
					}
					frontier = next;
				}
				for (NodeId anchor : frontier) {
					mark_has_anchor(p_dom, anchor, h);
				}
				if (hc.wide && !tree) {
					// It reads what is around its element: any ancestor, earlier sibling and descendant of E can be the anchor.
					for (NodeId a = p_dom.get(p_entry.node).parent; a != INVALID_NODE && p_dom.get(a).type == NODE_ELEMENT; a = p_dom.get(a).parent) {
						mark_has_anchor(p_dom, a, h);
						for (NodeId sib = p_dom.get(a).prev_sibling; sib != INVALID_NODE; sib = p_dom.get(sib).prev_sibling) {
							mark_has_anchor(p_dom, sib, h);
						}
					}
					for (NodeId sib = p_dom.get(p_entry.node).prev_sibling; sib != INVALID_NODE; sib = p_dom.get(sib).prev_sibling) {
						mark_has_anchor(p_dom, sib, h);
					}
					for (NodeId n = p_dom.next_in_tree_order(p_entry.node, p_entry.node); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, p_entry.node)) {
						mark_has_anchor(p_dom, n, h);
					}
				}
			}
		}
	}
}

uint8_t StyleEngine::Impl::invalidation_flags(const StyleInvalidation &p_entry) const {
	switch (p_entry.kind) {
		case INVALIDATE_CLASS: {
			if (quirks_mode) {
				return inv_class_any | inv_class_union; // names match without regard to case there: any class selector may read it
			}
			const uint8_t *f = tix().inv_class.getptr(p_entry.name);
			return inv_class_any | (f ? *f : 0);
		}
		case INVALIDATE_ID: {
			if (quirks_mode) {
				return inv_id_any | inv_id_union;
			}
			const uint8_t *f = tix().inv_id.getptr(p_entry.name);
			return inv_id_any | (f ? *f : 0);
		}
		case INVALIDATE_ATTRIBUTE: {
			const uint8_t *f = tix().inv_attr.getptr(p_entry.name);
			// A table's border, a body's link colour and so on feed the presentational hints of the elements below.
			// `dir` is inherited by the elements below it, and `:dir()` reads it from any ancestor.
			static const StringName dir_name("dir");
			// The attributes the pseudo-classes are derived from (:checked, :disabled, :lang, :dir, :link ...) are not the style attribute or the
			// ones only selectors read (data-*, aria-*, title ...), which
			// a selector reads only by name (f): a script writing a parent's inline style does not restyle every element below it.
			static const StringName style_name("style");
			return ((p_entry.name == style_name || attribute_read_by_selectors_only(p_entry.name)) ? 0 : inv_attr_any) | (f ? *f : 0) | ((p_entry.name == dir_name || css_presentational_hint_reaches_descendants(p_entry.name)) ? INV_DESCENDANTS : 0);
		}
		case INVALIDATE_STATE:
			return ((p_entry.state_bits & inv_state_descendants) ? INV_DESCENDANTS : 0) | ((p_entry.state_bits & inv_state_siblings) ? INV_SIBLINGS : 0);
		case INVALIDATE_TREE:
			return 0; // Only a :has() reads a child list change from further up (apply_has_invalidation()).
	}
	return 0;
}

// Whether p_node is what an invalidation set's subject key names (always, when it has no key).
static bool state_set_key_matches(const Node &p_node, SimpleSelectorType p_type, const StringName &p_name, bool p_quirks) {
	switch (p_type) {
		case SEL_ID:
			return p_quirks || p_node.id == p_name; // in quirks mode the case of a name does not matter: keep every candidate
		case SEL_CLASS:
			return p_quirks || p_node.classes.has(p_name);
		case SEL_TYPE:
			return p_node.tag == p_name;
		default:
			return true;
	}
}

bool StyleEngine::Impl::inv_key_matches(const Node &p_node, SimpleSelectorType p_type, const StringName &p_name) const {
	switch (p_type) {
		case SEL_ID:
			return quirks_mode ? quirk_name(p_node.id) == p_name : p_node.id == p_name;
		case SEL_CLASS:
			if (!quirks_mode) {
				return p_node.classes.has(p_name);
			}
			for (const StringName &c : p_node.classes) {
				if (quirk_name(c) == p_name) {
					return true;
				}
			}
			return false;
		case SEL_TYPE:
			return p_node.tag == p_name;
		default:
			return true;
	}
}

// The states no code but a selector reads, and for which the reads of the selectors say whether an element needs its style again.
static constexpr uint32_t STATES_READ_BY_SELECTORS_ONLY = STATE_HOVER | STATE_ACTIVE | STATE_FOCUS | STATE_FOCUS_VISIBLE | STATE_FOCUS_WITHIN | STATE_TARGET | STATE_GAMEPAD | STATE_DRAGGING | STATE_DROP_TARGET | STATE_DRAG_IMAGE;

// Whether a state flip or an attribute write that only selectors read (Dom::_mark_style_maybe()) can change what matches the element it
// happened on: a selector has it on its subject, and the subject can be this element.
bool StyleEngine::Impl::style_read_by_change(const Dom &p_dom, const StyleInvalidation &p_entry) const {
	if (has_attr_function) {
		return true;
	}
	const Node &n = p_dom.get(p_entry.node);
	if (p_entry.kind == INVALIDATE_STATE) {
		if (p_entry.state_bits & ~STATES_READ_BY_SELECTORS_ONLY) {
			return true;
		}
		for (const ReadKey &k : tix().reads.states) {
			if ((k.bits & p_entry.state_bits) && inv_key_matches(n, k.type, k.name)) {
				return true;
			}
		}
		if (ua_index) {
			for (const ReadKey &k : ua_index->reads.states) {
				if ((k.bits & p_entry.state_bits) && inv_key_matches(n, k.type, k.name)) {
					return true;
				}
			}
		}
		return false;
	}
	if (p_entry.kind == INVALIDATE_ATTRIBUTE) {
		if (const LocalVector<ReadKey> *list = tix().reads.attrs.getptr(p_entry.name)) {
			for (const ReadKey &k : *list) {
				if (inv_key_matches(n, k.type, k.name)) {
					return true;
				}
			}
		}
		if (ua_index) {
			if (const LocalVector<ReadKey> *list = ua_index->reads.attrs.getptr(p_entry.name)) {
				for (const ReadKey &k : *list) {
					if (inv_key_matches(n, k.type, k.name)) {
						return true;
					}
				}
			}
		}
		return false;
	}
	return true;
}

// Restyles the elements a changed name on p_node reaches (what the keys name: below it, after it, below what is after it).
void StyleEngine::Impl::apply_inv_keys(Dom &p_dom, NodeId p_node, const LocalVector<InvKey> &p_keys) {
	uint8_t all = 0;
	for (const InvKey &k : p_keys) {
		all |= k.flags;
	}
	auto reaches = [&](const Node &p_target, uint8_t p_mask) {
		for (const InvKey &k : p_keys) {
			if ((k.flags & p_mask) && inv_key_matches(p_target, k.type, k.name)) {
				return true;
			}
		}
		return false;
	};
	if (all & INV_DESCENDANTS) {
		for (NodeId n = p_dom.next_in_tree_order(p_node, p_node); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, p_node)) {
			const Node &node = p_dom.get(n);
			if (node.type == NODE_ELEMENT && reaches(node, INV_DESCENDANTS)) {
				p_dom.mark_dirty(n, DIRTY_STYLE);
			}
		}
	}
	if (all & (INV_SIBLINGS | INV_SIBLING_DESCENDANTS)) {
		for (NodeId s = p_dom.get(p_node).next_sibling; s != INVALID_NODE; s = p_dom.get(s).next_sibling) {
			if (p_dom.get(s).type != NODE_ELEMENT) {
				continue;
			}
			if ((all & INV_SIBLINGS) && reaches(p_dom.get(s), INV_SIBLINGS)) {
				p_dom.mark_dirty(s, DIRTY_STYLE);
			}
			if (all & INV_SIBLING_DESCENDANTS) {
				for (NodeId n = p_dom.next_in_tree_order(s, s); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, s)) {
					const Node &node = p_dom.get(n);
					if (node.type == NODE_ELEMENT && reaches(node, INV_SIBLING_DESCENDANTS)) {
						p_dom.mark_dirty(n, DIRTY_STYLE);
					}
				}
			}
		}
	}
}

// Turns the Dom's change log into dirty bits: the element itself is dirty already; this adds the descendants and the
// following siblings that a selector can read the change from, and takes the bit off an element that a state flip or an attribute write
// marked and no selector reads it from.
void StyleEngine::Impl::apply_invalidations(Dom &p_dom) {
	if (has_has_selectors) {
		has_produced.clear();
		has_tree_done.clear();
	}
	LocalVector<InvKey> keyed;
	for (const StyleInvalidation &e : p_dom.get_style_invalidations()) {
		if (!p_dom.is_alive(e.node)) {
			continue;
		}
		if ((e.kind == INVALIDATE_STATE || e.kind == INVALIDATE_ATTRIBUTE) && p_dom.get(e.node).style_maybe && style_read_by_change(p_dom, e)) {
			p_dom.get_mut(e.node).style_maybe = false; // a selector reads it here: the bit stays
		}
		const uint8_t f = invalidation_flags(e);
		if (has_has_selectors) {
			apply_has_invalidation(p_dom, e);
		}
		{
			// A customizable select's options are cascaded under its ::picker(select) part, which is no ancestor of theirs: when the part is
			// invalidated (it is `:popover-open` now, a rule for its state), they are too, or they keep the style of the picker as it was.
			static const StringName picker_tag("-godot-pe-picker");
			const Node &en = p_dom.get(e.node);
			if (en.internal && en.tag == picker_tag && en.parent != INVALID_NODE) {
				static const StringName option_tag("option"), optgroup_tag("optgroup");
				for (NodeId s = p_dom.get(en.parent).first_child; s != INVALID_NODE; s = p_dom.get(s).next_sibling) {
					const Node &sn = p_dom.get(s);
					if (!sn.internal && sn.type == NODE_ELEMENT && (sn.tag == option_tag || sn.tag == optgroup_tag)) {
						p_dom.mark_dirty(s, DIRTY_STYLE);
					}
				}
			}
		}
		if (f & INV_DESCENDANTS) {
			p_dom.mark_dirty(e.node, DIRTY_STYLE);
			p_dom.add_dirty_bits(e.node, DIRTY_SUBTREE_STYLE);
		}
		if (f & INV_SIBLINGS) {
			for (NodeId s = p_dom.get(e.node).next_sibling; s != INVALID_NODE; s = p_dom.get(s).next_sibling) {
				if (p_dom.get(s).type == NODE_ELEMENT) {
					p_dom.mark_dirty(s, DIRTY_STYLE);
					if (has_ancestor_deps) {
						p_dom.add_dirty_bits(s, DIRTY_SUBTREE_STYLE);
					}
				}
			}
		}
		if ((f & INV_PREVIOUS) && p_dom.get(e.node).parent != INVALID_NODE) {
			for (NodeId s = p_dom.get(p_dom.get(e.node).parent).first_child; s != INVALID_NODE && s != e.node; s = p_dom.get(s).next_sibling) {
				if (p_dom.get(s).type == NODE_ELEMENT) {
					p_dom.mark_dirty(s, DIRTY_STYLE);
					if (has_ancestor_deps) {
						p_dom.add_dirty_bits(s, DIRTY_SUBTREE_STYLE);
					}
				}
			}
		}
		// The elements the selectors that read this name from this element reach: all of them in one walk of the subtree and one of the siblings.
		keyed.clear();
		{
			const HashMap<StringName, LocalVector<InvKey>> *by_name = nullptr;
			switch (e.kind) {
				case INVALIDATE_CLASS:
					by_name = &tix().inv_class_keys;
					break;
				case INVALIDATE_ID:
					by_name = &tix().inv_id_keys;
					break;
				case INVALIDATE_ATTRIBUTE:
					by_name = &tix().inv_attr_keys;
					break;
				default:
					break;
			}
			if (by_name && !by_name->is_empty()) {
				if (const LocalVector<InvKey> *list = by_name->getptr(e.kind == INVALIDATE_ATTRIBUTE ? e.name : quirk_name(e.name))) {
					for (const InvKey &k : *list) {
						add_inv_key(keyed, k);
					}
				}
			}
		}
		if (e.kind == INVALIDATE_STATE) {
			for (const StateInvalidationSet &set : tix().state_sets) {
				if ((set.bits & e.state_bits) == 0 || (!set.compound_empty && !css_selector_matches(set.compound, p_dom, e.node))) {
					continue;
				}
				const bool is_keyed = set.key_type != SEL_UNIVERSAL;
				if (is_keyed) {
					// One walk for the keys of every set that applies (the siblings' subtrees are the ones a set with both flags reaches).
					InvKey k;
					k.type = set.key_type;
					k.name = set.key_type == SEL_TYPE ? set.key_name : quirk_name(set.key_name);
					k.flags = ((set.flags & INV_DESCENDANTS) ? INV_DESCENDANTS : 0) | ((set.flags & INV_SIBLINGS) ? INV_SIBLINGS : 0) | ((set.flags & INV_SIBLINGS) && (set.flags & INV_DESCENDANTS) ? INV_SIBLING_DESCENDANTS : 0);
					add_inv_key(keyed, k);
					continue;
				}
				if (set.flags & INV_DESCENDANTS) {
					p_dom.mark_dirty(e.node, DIRTY_STYLE);
					p_dom.add_dirty_bits(e.node, DIRTY_SUBTREE_STYLE);
				}
				if (set.flags & INV_SIBLINGS) {
					for (NodeId s = p_dom.get(e.node).next_sibling; s != INVALID_NODE; s = p_dom.get(s).next_sibling) {
						if (p_dom.get(s).type != NODE_ELEMENT) {
							continue;
						}
						p_dom.mark_dirty(s, DIRTY_STYLE);
						if (set.flags & INV_DESCENDANTS) {
							p_dom.add_dirty_bits(s, DIRTY_SUBTREE_STYLE);
						}
					}
				}
			}
		}
		if (!keyed.is_empty()) {
			apply_inv_keys(p_dom, e.node, keyed);
		}
	}
	for (const NodeId n : p_dom.get_style_maybe_nodes()) {
		if (n < p_dom.size() && p_dom.is_alive(n) && p_dom.get(n).style_maybe) {
			Node &nn = p_dom.get_mut(n);
			nn.style_maybe = false;
			nn.dirty &= ~DIRTY_STYLE; // no selector reads the change from this element
		}
	}
	p_dom.clear_style_invalidations();
}

// What the cascade chose for one element, as a 64 bit number: the winning declaration of every property (they are
// pointers into the rule index, which lives until the next rebuild, which also empties the share cache).
// What names a winning declaration: its address, and for one of a `style` attribute the text of the attribute and the place in it, so
// elements with the same attribute have the same signature.
static _FORCE_INLINE_ uint64_t _declaration_key(const Winner &p_winner, uint64_t p_inline_hash) {
	if (!p_winner.set || p_winner.set->origin != ORIGIN_INLINE || !p_winner.decl) {
		return (uint64_t)(uintptr_t)p_winner.decl;
	}
	return p_inline_hash + 0x9E3779B97F4A7C15ull * (uint64_t)(p_winner.decl - p_winner.set->decls.ptr() + 1);
}

uint64_t StyleEngine::Impl::cascade_signature(const CascadeResult &c, uint64_t p_inline_hash) const {
	uint64_t h = 0x9E3779B97F4A7C15ull * (uint64_t)(c.touched.size() + 1);
	for (uint16_t p : c.touched) {
		const Winner &w = c.winners[p];
		uint64_t x = ((uint64_t)p << 48) ^ _declaration_key(w, p_inline_hash);
		x *= 0xBF58476D1CE4E5B9ull;
		x ^= x >> 31;
		h += x;
		const Winner &u = c.ua_winners[p];
		if (u.decl) {
			uint64_t y = ((uint64_t)(p + 1000) << 48) ^ (uint64_t)(uintptr_t)u.decl;
			y *= 0x94D049BB133111EBull;
			y ^= y >> 29;
			h += y;
		}
	}
	for (const KeyValue<StringName, Winner> &kv : c.custom) {
		uint64_t x = ((uint64_t)kv.key.hash() << 32) ^ _declaration_key(kv.value, p_inline_hash);
		x *= 0xD6E8FEB86659FD93ull;
		x ^= x >> 32;
		h += x;
	}
	return h;
}

// ---- Fingerprints for style sharing (see StyleEngine::Impl::FpNode) ----

void StyleEngine::Impl::fp_reset() {
	fp_ok = true;
	ix.fp_classes.clear();
	ix.fp_ids.clear();
	fp_state_mask = 0;
	ix.fp_leaves.clear();
	ix.fp_leaf_index.clear();
	ix.fp_leaves_by_tag.clear();
	ix.fp_leaves_any.clear();
	ix.fp_leaves_by_attribute.clear();
	fp_reset_tables();
}

void StyleEngine::Impl::fp_reset_tables() {
	fp_nodes.clear();
	fp_head.clear();
	fp_hint_ids.clear();
	element_shares.clear();
	fp_nodes.push_back(FpNode()); // The document.
}

// What a leaf is looked up by while the leaves are made: everything about it that its result can depend on.
String StyleEngine::Impl::fp_leaf_key(const SimpleSelector &p_simple, const FpLeaf &p_leaf) {
	// Every text field is length-prefixed, so that no two different leaves can spell the same key.
	auto field = [](const String &p_text) { return itos(p_text.length()) + ":" + p_text; };
	String key;
	for (const int64_t number : { (int64_t)p_simple.type, (int64_t)p_simple.attr_op, (int64_t)p_simple.case_insensitive, (int64_t)p_simple.pseudo, (int64_t)p_simple.nth_a(), (int64_t)p_simple.nth_b() }) {
		key += String::num_int64(number);
		key += '/';
	}
	key += field(String(p_simple.name)) + field(p_simple.value()) + field(String(p_leaf.tag)) + field(String(p_leaf.id));
	for (const StringName &c : p_leaf.classes) {
		key += field(String(c));
	}
	if (p_simple.argument()) {
		key += "@" + String::num_int64((int64_t)(uintptr_t)p_simple.argument());
	}
	return key;
}

// A leaf is one simple selector whose result the matcher computes from more than the key fields: an attribute selector, or a
// pseudo-class that reads the tree or the element's attributes. Its result is part of the fingerprint of the element it is
// asked about.
void StyleEngine::Impl::fp_add_leaf(const SimpleSelector &p_simple, const CompoundSelector &p_compound) {
	FpLeaf leaf;
	leaf.simple = &p_simple;
	for (const SimpleSelector &o : p_compound.simple) {
		if (o.type == SEL_TYPE && leaf.tag == StringName()) {
			leaf.tag = o.name;
		} else if (o.type == SEL_ID && leaf.id == StringName()) {
			leaf.id = o.name;
		} else if (o.type == SEL_CLASS) {
			leaf.classes.push_back(o.name);
		}
	}
	const String key = fp_leaf_key(p_simple, leaf);
	if (ix.fp_leaf_index.has(key)) {
		return;
	}
	const int index = ix.fp_leaves.size();
	ix.fp_leaf_index[key] = index;
	if (p_simple.type == SEL_ATTRIBUTE) {
		ix.fp_leaves_by_attribute[p_simple.name].push_back(index);
	} else if (leaf.tag != StringName()) {
		ix.fp_leaves_by_tag[leaf.tag].push_back(index);
	} else {
		ix.fp_leaves_any.push_back(index);
	}
	ix.fp_leaves.push_back(leaf);
}

// In quirks mode a bare :hover or :active (no type, class, id, attribute or other pseudo-class beside it) matches links only, so
// whether the element is one is part of what the fingerprint of an element holds.
void StyleEngine::Impl::fp_add_quirk_link_leaf() {
	if (!quirks_mode) {
		return;
	}
	static CompoundSelector none;
	fp_add_leaf(quirk_link_simple(), none);
}

const SimpleSelector &StyleEngine::Impl::quirk_link_simple() {
	static SimpleSelector link;
	link.type = SEL_PSEUDO_CLASS;
	link.pseudo = PSEUDO_LINK;
	return link;
}

void StyleEngine::Impl::fp_collect_selector(const Selector &p_selector) {
	for (const CompoundSelector &c : p_selector.compounds) {
		for (const SimpleSelector &ss : c.simple) {
			switch (ss.type) {
				case SEL_ID:
					ix.fp_ids.insert(quirk_name(ss.name));
					break;
				case SEL_CLASS:
					ix.fp_classes.insert(quirk_name(ss.name));
					break;
				case SEL_ATTRIBUTE:
					fp_add_leaf(ss, c);
					break;
				case SEL_PSEUDO_CLASS:
					switch (ss.pseudo) {
						case PSEUDO_HOVER:
							fp_state_mask |= STATE_HOVER;
							fp_add_quirk_link_leaf();
							break;
						case PSEUDO_ACTIVE:
							fp_state_mask |= STATE_ACTIVE;
							fp_add_quirk_link_leaf();
							break;
						case PSEUDO_FOCUS:
							fp_state_mask |= STATE_FOCUS;
							break;
						case PSEUDO_FOCUS_VISIBLE:
							fp_state_mask |= STATE_FOCUS_VISIBLE;
							break;
						case PSEUDO_FOCUS_WITHIN:
							fp_state_mask |= STATE_FOCUS_WITHIN;
							break;
						case PSEUDO_CHECKED:
							fp_state_mask |= STATE_CHECKED;
							break;
						case PSEUDO_TARGET:
							fp_state_mask |= STATE_TARGET;
							break;
						case PSEUDO_GAMEPAD:
							fp_state_mask |= STATE_GAMEPAD;
							break;
						case PSEUDO_DRAGGING:
							fp_state_mask |= STATE_DRAGGING;
							break;
						case PSEUDO_DROP_TARGET:
							fp_state_mask |= STATE_DROP_TARGET;
							break;
						case PSEUDO_DRAG_IMAGE:
							fp_state_mask |= STATE_DRAG_IMAGE;
							break;
						case PSEUDO_NOT:
						case PSEUDO_IS:
						case PSEUDO_WHERE:
							if (ss.argument()) {
								for (const Selector &inner : ss.argument()->selectors) {
									fp_collect_selector(inner);
								}
							}
							break;
						case PSEUDO_ROOT:
						case PSEUDO_SCOPE: // The fingerprint says whether the element is the document element.
						case PSEUDO_VISITED:
						case PSEUDO_NONE:
							break;
						default:
							// Reads the tree, the attributes or the text: a leaf (an `of S` argument is read by the leaf itself).
							fp_add_leaf(ss, c);
							break;
					}
					break;
				default:
					break;
			}
		}
	}
}

static _FORCE_INLINE_ uint64_t fp_mix(uint64_t h, uint64_t v) {
	h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
	h *= 0xBF58476D1CE4E5B9ull;
	return h ^ (h >> 29);
}

// The id of the fingerprint of p_node, whose parent has fingerprint p_parent_fp: interned by exact comparison.
uint32_t StyleEngine::Impl::fp_node_for(const Dom &p_dom, NodeId p_node, uint32_t p_parent_fp) {
	const Node &n = p_dom.get(p_node);
	FpNode &t = fp_tmp;
	t.parent = p_parent_fp;
	t.tag = n.tag;
	t.id = (n.id != StringName() && tix().fp_ids.has(quirk_name(n.id))) ? n.id : StringName();
	t.classes.clear();
	for (const StringName &c : n.classes) {
		if (tix().fp_classes.has(quirk_name(c))) {
			// Insertion into a sorted, duplicate-free list: the same set of classes always gives the same list.
			uint32_t at = t.classes.size();
			bool dup = false;
			for (uint32_t i = 0; i < t.classes.size(); i++) {
				if (t.classes[i] == c) {
					dup = true;
					break;
				}
				if (c.hash() < t.classes[i].hash() || (c.hash() == t.classes[i].hash() && String(c) < String(t.classes[i]))) {
					at = i;
					break;
				}
			}
			if (!dup) {
				t.classes.insert(at, c);
			}
		}
	}
	t.state = n.state & fp_state_mask;
	t.is_root = n.parent == 0;
	t.hints = 0;
	{
		// Presentational attributes are cascade input that no selector reads: the text of the hints decides.
		const String &hint_text = hints_text(p_dom, p_node);
		if (!hint_text.is_empty()) {
			uint32_t *id = fp_hint_ids.getptr(hint_text);
			if (!id) {
				fp_hint_ids[hint_text] = fp_hint_ids.size() + 1;
				id = fp_hint_ids.getptr(hint_text);
			}
			t.hints = *id;
		}
	}
	t.sig.clear();
	auto eval_leaves = [&](const LocalVector<int> &p_list) {
		for (int li : p_list) {
			const FpLeaf &leaf = tix().fp_leaves[li];
			// In quirks mode ids and classes match without regard to case, which this exact prefilter cannot say: it is only an
			// optimisation (the selector is matched below), so it is left out there.
			if ((leaf.tag != StringName() && n.tag != leaf.tag) || (!quirks_mode && leaf.id != StringName() && n.id != leaf.id)) {
				continue;
			}
			bool ok = true;
			for (const StringName &c : leaf.classes) {
				if (!quirks_mode && !p_dom.has_class(p_node, c)) {
					ok = false;
					break;
				}
			}
			const bool lm = ok && css_simple_selector_matches(*leaf.simple, p_dom, p_node);
			if (lm) {
				t.sig.push_back((uint32_t)li);
			}
		}
	};
	if (!tix().fp_leaves.is_empty()) {
		if (const LocalVector<int> *l = tix().fp_leaves_by_tag.getptr(n.tag)) {
			eval_leaves(*l);
		}
		eval_leaves(tix().fp_leaves_any);
		if (!tix().fp_leaves_by_attribute.is_empty()) {
			for (const Attribute &a : n.attributes) {
				if (const LocalVector<int> *l = tix().fp_leaves_by_attribute.getptr(a.name)) {
					eval_leaves(*l);
				}
			}
		}
	}
	// The lists of leaves are by tag, by attribute and for any tag: put in order, the same set is always the same list.
	if (t.sig.size() > 1) {
		SortArray<uint32_t> sorter;
		sorter.sort(t.sig.ptr(), t.sig.size());
		uint32_t kept = 1;
		for (uint32_t i = 1; i < t.sig.size(); i++) {
			if (t.sig[i] != t.sig[kept - 1]) {
				t.sig[kept++] = t.sig[i];
			}
		}
		t.sig.resize(kept);
	}
	uint64_t h = fp_mix(p_parent_fp, t.tag.hash());
	h = fp_mix(h, t.id.hash());
	for (const StringName &c : t.classes) {
		h = fp_mix(h, c.hash());
	}
	h = fp_mix(h, ((uint64_t)t.state << 1) | (t.is_root ? 1 : 0));
	h = fp_mix(h, t.hints);
	for (const uint32_t leaf : t.sig) {
		h = fp_mix(h, leaf + 1);
	}
	uint32_t *head = fp_head.getptr(h);
	if (head) {
		for (uint32_t i = *head; i != 0; i = fp_nodes[i].next_same_hash) {
			const FpNode &o = fp_nodes[i];
			if (o.parent == t.parent && o.tag == t.tag && o.id == t.id && o.state == t.state && o.is_root == t.is_root && o.hints == t.hints && o.classes.size() == t.classes.size()) {
				bool same = true;
				for (uint32_t k = 0; k < t.classes.size() && same; k++) {
					same = o.classes[k] == t.classes[k];
				}
				same = same && o.sig.size() == t.sig.size();
				for (uint32_t k = 0; k < t.sig.size() && same; k++) {
					same = o.sig[k] == t.sig[k];
				}
				if (same) {
					return i;
				}
			}
		}
	}
	const uint32_t index = fp_nodes.size();
	FpNode made = t;
	made.next_same_hash = head ? *head : 0;
	fp_nodes.push_back(made);
	fp_head[h] = index;
	return index;
}

// Whether one of the properties that a rule gives `inherit` (a non-inherited one the child reads from its parent) has another value.
bool StyleEngine::Impl::inherit_props_differ(const ComputedStyle &p_old, const ComputedStyle &p_new) const {
	if (inherit_known & INHERIT_VERTICAL_ALIGN) {
		if (p_old.vertical_align.kind != p_new.vertical_align.kind || !(p_old.vertical_align.length == p_new.vertical_align.length)) {
			return true;
		}
	}
	if ((inherit_known & INHERIT_TEXT_OVERFLOW) && p_old.misc().text_overflow != p_new.misc().text_overflow) {
		return true;
	}
	if ((inherit_known & INHERIT_OVERFLOW) && (p_old.overflow_x != p_new.overflow_x || p_old.overflow_y != p_new.overflow_y || p_old.overflow_propagated != p_new.overflow_propagated)) {
		return true;
	}
	if ((inherit_known & INHERIT_SCROLLBAR_WIDTH) && p_old.scroll_anchor().scrollbar_width != p_new.scroll_anchor().scrollbar_width) {
		return true;
	}
	if ((inherit_known & INHERIT_SCROLLBAR_COLOR) && (p_old.inherited_ui().scrollbar_color_auto != p_new.inherited_ui().scrollbar_color_auto || p_old.inherited_ui().scrollbar_thumb_color != p_new.inherited_ui().scrollbar_thumb_color || p_old.inherited_ui().scrollbar_track_color != p_new.inherited_ui().scrollbar_track_color)) {
		return true;
	}
	return false;
}

// Whether a child inherits something different from p_new than from p_old. r_only_custom: the difference is in the custom
// properties alone.
bool StyleEngine::Impl::inherited_differs(const ComputedStyle &p_old, const ComputedStyle &p_new, bool *r_only_custom) {
	if (p_old.appearance != p_new.appearance) {
		if (r_only_custom) {
			*r_only_custom = false;
		}
		return true; // The parts of a control take its appearance.
	}
	StyleScratch &scratch = style_scratch();
	ComputedStyle &probe_a = scratch.probe_a;
	ComputedStyle &probe_b = scratch.probe_b;
	css_style_inherit_from(p_old, probe_a);
	css_style_inherit_from(p_new, probe_b);
	if (css_diff_styles(probe_a, probe_b) == 0) {
		return false;
	}
	if (r_only_custom) {
		probe_b.custom_properties = probe_a.custom_properties;
		*r_only_custom = css_diff_styles(probe_a, probe_b) == 0;
	}
	return true;
}

static uint16_t cascade_uses_customs(const CascadeResult &c) {
	uint16_t reads = 0;
	if (!c.custom.is_empty()) {
		reads |= CUSTOMS_ANY; // it declares custom properties of its own: what it inherits is not all it has
	}
	for (uint16_t p : c.touched) {
		if (c.winners[p].decl && c.winners[p].decl->has_var) {
			reads |= c.winners[p].decl->var_names != 0 ? c.winners[p].decl->var_names : uint16_t(CUSTOMS_ANY | 0x7FFF);
		}
	}
	return reads;
}

StyleEngine::Impl::RegistrationError StyleEngine::Impl::make_registration(const String &p_syntax, bool p_inherits, bool p_has_initial, const CssTokenList &p_initial, RegisteredProperty &r_out) {
	RegisteredProperty rp;
	rp.inherits = p_inherits;
	if (!css_parse_syntax(p_syntax, rp.syntax)) {
		return REG_BAD_SYNTAX;
	}
	if (p_has_initial) {
		if (rp.syntax.universal) {
			if (css_has_var(p_initial)) {
				return REG_NOT_INDEPENDENT;
			}
			if (!p_initial.is_empty() && !css_value_is_valid_universal(p_initial)) {
				return REG_BAD_INITIAL;
			}
			rp.has_initial = !p_initial.is_empty();
			rp.initial = p_initial;
		} else {
			ComputedStyle scratch;
			StyleContext ctx = make_context(scratch, nullptr, nullptr, INVALID_NODE);
			if (!css_syntax_compute(rp.syntax, p_initial, ctx, rp.initial)) {
				return REG_BAD_INITIAL;
			}
			if (!css_value_is_computationally_independent(p_initial)) {
				return REG_NOT_INDEPENDENT;
			}
			rp.has_initial = true;
		}
	} else if (!rp.syntax.universal) {
		return REG_NO_INITIAL;
	}
	r_out = rp;
	return REG_OK;
}

// A media query of the sheets the index is made from. One that reads the viewport is kept with its answer: a resize asks it again and
// makes the index again only when an answer is another.
bool StyleEngine::Impl::media_matches(const CssTokenList &p_prelude) const {
	const uint32_t before = css_viewport_read_count();
	const bool matches = css_media_query_matches(p_prelude, env);
	const uint32_t reads = css_viewport_read_count() - before;
	if (reads != 0) {
		media_reads_of_index += reads;
		MediaCheck check;
		check.prelude = p_prelude;
		check.result = matches;
		const_cast<Impl *>(this)->media_checks.push_back(check);
	}
	return matches;
}

void StyleEngine::Impl::walk_rule(const CssStyleSheetData *p_sheet, int p_rule, CascadeOrigin p_origin, int p_depth) {
	if (p_depth > 32 || p_rule < 0 || p_rule >= p_sheet->rules.size()) {
		return;
	}
	const CssRule &r = p_sheet->rules[p_rule];
	switch (r.type) {
		case CSS_RULE_STYLE:
			add_style_rule(p_sheet, p_rule, p_origin);
			for (int n : r.nested_rules) {
				walk_rule(p_sheet, n, p_origin, p_depth + 1);
			}
			break;
		case CSS_RULE_MEDIA:
			index_saw_media = true;
			if (media_matches(r.at().prelude)) {
				for (int c : r.at().child_rules) {
					walk_rule(p_sheet, c, p_origin, p_depth + 1);
				}
			}
			break;
		case CSS_RULE_SUPPORTS:
			if (css_supports_condition_matches(r.at().prelude)) {
				for (int c : r.at().child_rules) {
					walk_rule(p_sheet, c, p_origin, p_depth + 1);
				}
			}
			break;
		case CSS_RULE_LAYER: {
			if (!r.at().layer_names.is_empty()) {
				for (const String &name : r.at().layer_names) {
					layer_path(layer_base(current_layer), name); // A statement only says where each layer sits in the order.
				}
				break;
			}
			const int saved = current_layer;
			current_layer = r.at().name.is_empty() ? layer_find_or_add(layer_base(current_layer), StringName("#anonymous" + itos(anonymous_layers++))) : layer_path(layer_base(current_layer), r.at().name);
			for (int c : r.at().child_rules) {
				walk_rule(p_sheet, c, p_origin, p_depth + 1);
			}
			current_layer = saved;
			break;
		}
		case CSS_RULE_SCOPE: {
			ScopeInfo info;
			info.start = r.at().scope_start.selectors.is_empty() ? nullptr : &r.at().scope_start;
			info.end = r.at().has_scope_end ? &r.at().scope_end : nullptr;
			for (const SelectorList *list : { info.start, info.end }) {
				if (!list) {
					continue;
				}
				// A change of a class, attribute or state that the scope's root or limit selector reads can move every element below it
				// in or out of the scope.
				for (const Selector &sel : list->selectors) {
					fp_collect_selector(sel);
					register_invalidation_all(sel, INV_DESCENDANTS | INV_SIBLINGS);
					register_has_selector(sel, INV_DESCENDANTS);
					if (selector_is_structural(sel)) {
						has_structural_nonsubject = true;
						has_structural_from_end = true;
					}
					has_ancestor_deps = has_ancestor_deps || sel.compounds.size() > 1;
				}
			}
			const int index = scopes.size();
			scopes.push_back(info);
			scope_stack.push_back(index);
			for (int c : r.at().child_rules) {
				walk_rule(p_sheet, c, p_origin, p_depth + 1);
			}
			scope_stack.resize(scope_stack.size() - 1);
			break;
		}
		case CSS_RULE_STARTING_STYLE:
			starting_depth++;
			for (int c : r.at().child_rules) {
				walk_rule(p_sheet, c, p_origin, p_depth + 1);
			}
			starting_depth--;
			break;
		case CSS_RULE_CONTAINER: {
			// The rules inside apply to the elements whose nearest query container matches the condition; the style rules
			// below carry it (DeclSet::container_conds) and each_match() evaluates it per element.
			ContainerCondition cond;
			cond.rule = &r;
			cond.name = StringName(r.at().name);
			cond.axes = css_container_query_axes(r.at().prelude, !r.at().name.is_empty());
			const int index = container_conditions.size();
			container_conditions.push_back(cond);
			container_stack.push_back(index);
			has_container_rules = true;
			for (int c : r.at().child_rules) {
				walk_rule(p_sheet, c, p_origin, p_depth + 1);
			}
			container_stack.resize(container_stack.size() - 1);
			break;
		}
		case CSS_RULE_VIEW_TRANSITION:
			if (current_confine != StringName()) {
				break;
			}
			for (const CssDeclaration &d : r.declarations) {
				if (d.name == SNAME("navigation")) {
					for (const CssToken &t : d.value) {
						if (t.type == CSS_TOKEN_IDENT) {
							view_transition_navigation = css_ascii_eq(t.value, "auto"); // the last rule says
						}
					}
				} else if (d.name == SNAME("types")) {
					// `types: none | <custom-ident>+` (space separated; the last rule says): the initial types of a cross-document transition.
					view_transition_types.clear();
					for (const CssToken &t : d.value) {
						if (t.type == CSS_TOKEN_IDENT && !css_ascii_eq(t.value, "none")) {
							view_transition_types.push_back(t.value);
						}
					}
				}
			}
			break;
		case CSS_RULE_KEYFRAMES:
			keyframes[StringName(r.at().name)] = &r;
			break;
		case CSS_RULE_POSITION_TRY:
			position_try[StringName(r.at().name)] = &r;
			break;
		case CSS_RULE_COUNTER_STYLE:
			counter_styles.add_rule(r);
			break;
		case CSS_RULE_FONT_FACE:
			font_faces.push_back(&r);
			break;
		case CSS_RULE_PROPERTY: {
			if (current_confine != StringName()) {
				break; // page-wide: not a confined mod's to register (task 829)
			}
			// A registration missing `syntax` or `inherits`, with a syntax or initial-value that does not parse, or without an
			// initial-value for a typed syntax is ignored whole, as Chrome does (the earlier registration of the name stays).
			String syntax;
			bool has_syntax = false, has_inherits = false, has_initial = false, inherits = true;
			CssTokenList initial;
			for (const CssDeclaration &d : r.declarations) {
				if (d.name == SNAME("syntax")) {
					has_syntax = d.value.size() == 1 && d.value[0].type == CSS_TOKEN_STRING;
					if (!has_syntax) {
						return;
					}
					syntax = d.value[0].value;
				} else if (d.name == SNAME("inherits")) {
					if (d.value.size() == 1 && d.value[0].type == CSS_TOKEN_IDENT && (css_ascii_eq(d.value[0].value, "true") || css_ascii_eq(d.value[0].value, "false"))) {
						inherits = css_ascii_eq(d.value[0].value, "true");
						has_inherits = true;
					} else {
						return;
					}
				} else if (d.name == SNAME("initial-value")) {
					has_initial = true;
					initial = d.value;
				}
			}
			RegisteredProperty rp;
			if (!has_syntax || !has_inherits || make_registration(syntax, inherits, has_initial, initial, rp) != REG_OK) {
				return;
			}
			registered[StringName(r.at().name)] = rp;
			break;
		}
		default:
			break;
	}
}

// Whether the conditions after the url of an @import hold: `@import url(x.css) layer(a) supports(display: grid) screen and (min-width: 600px)`.
// The layer is not a condition. supports() takes a condition or one declaration; what follows is a media query list.
bool StyleEngine::Impl::import_conditions_match(const CssRule &p_import) const {
	const CssTokenList &t = p_import.at().prelude;
	const int n = t.size();
	auto skip_args = [&](int p_open) { // the index after the matching close paren of the function at p_open
		int depth = 0;
		for (int k = p_open; k < n; k++) {
			if (t[k].type == CSS_TOKEN_FUNCTION || t[k].type == CSS_TOKEN_OPEN_PAREN) {
				depth++;
			} else if (t[k].type == CSS_TOKEN_CLOSE_PAREN && --depth == 0) {
				return k + 1;
			}
		}
		return n;
	};
	// The grammar is ordered: url, then at most one layer, then at most one supports(), then the media query list. Whatever follows
	// is the media query list as it stands, so a second layer(), a layer after supports() or a second supports() is an invalid query
	// that matches nothing.
	auto skip_space = [&](int k) {
		while (k < n && t[k].type == CSS_TOKEN_WHITESPACE) {
			k++;
		}
		return k;
	};
	int k = skip_space(n > 0 && t[0].type == CSS_TOKEN_FUNCTION ? skip_args(0) : 1); // (past url("..."))
	if (k < n && t[k].type == CSS_TOKEN_IDENT && t[k].value.to_lower() == "layer") {
		k = skip_space(k + 1);
	} else if (k < n && t[k].type == CSS_TOKEN_FUNCTION && t[k].value.to_lower() == "layer") {
		k = skip_space(skip_args(k));
	}
	if (k < n && t[k].type == CSS_TOKEN_FUNCTION && t[k].value.to_lower() == "supports") {
		const int end = skip_args(k);
		CssTokenList inner;
		for (int m = k + 1; m < end - 1; m++) {
			inner.push_back(t[m]);
		}
		int first = 0;
		while (first < inner.size() && inner[first].type == CSS_TOKEN_WHITESPACE) {
			first++;
		}
		// A condition starts with `not`, a parenthesis or a function (selector()); anything else is a declaration: `supports(display: grid)`.
		const bool condition = first < inner.size() && (inner[first].type == CSS_TOKEN_OPEN_PAREN || inner[first].type == CSS_TOKEN_FUNCTION || (inner[first].type == CSS_TOKEN_IDENT && inner[first].value.to_lower() == "not"));
		if (!condition) {
			CssToken open, close;
			open.type = CSS_TOKEN_OPEN_PAREN;
			close.type = CSS_TOKEN_CLOSE_PAREN;
			inner.insert(0, open);
			inner.push_back(close);
		}
		if (!css_supports_condition_matches(inner)) {
			return false;
		}
		k = skip_space(end);
	}
	CssTokenList media;
	for (; k < n; k++) {
		media.push_back(t[k]);
	}
	bool any = false;
	for (const CssToken &tok : media) {
		any = any || tok.type != CSS_TOKEN_WHITESPACE;
	}
	return !any || media_matches(media);
}

void StyleEngine::Impl::register_sheet(const CssStyleSheetData *p_sheet, CascadeOrigin p_origin, bool p_in_layer, const String &p_layer, const Vector<String> *p_declare, const Vector<const CssRule *> *p_imports) {
	if (!p_sheet) {
		return;
	}
	if (p_declare) {
		for (const String &name : *p_declare) {
			layer_path(layer_base(0), name);
		}
	}
	if (p_imports) {
		for (const CssRule *rule : *p_imports) {
			if (!import_conditions_match(*rule)) {
				return;
			}
		}
	}
	const int saved = current_layer;
	if (p_in_layer) {
		current_layer = p_layer.is_empty() ? layer_find_or_add(layer_base(0), StringName("#anonymous" + itos(anonymous_layers++))) : layer_path(layer_base(0), p_layer);
	}
	for (int r : p_sheet->top_level) {
		walk_rule(p_sheet, r, p_origin, 0);
	}
	current_layer = saved;
}

// ---- @layer, @scope ----

int StyleEngine::Impl::layer_base(int p_parent) {
	// A confined mod's `@layer` names are its own, so `@layer b, a;` in one does not reorder the game's layers (task 829).
	return p_parent == 0 && current_confine != StringName() ? layer_find_or_add(0, StringName("#mod-" + String(current_confine))) : p_parent;
}

int StyleEngine::Impl::layer_find_or_add(int p_parent, const StringName &p_name) {
	for (int c : layer_nodes[p_parent].children) {
		if (layer_nodes[c].name == p_name && !String(p_name).begins_with("#anonymous")) {
			return c;
		}
	}
	LayerNode node;
	node.name = p_name;
	node.parent = p_parent;
	const int index = layer_nodes.size();
	layer_nodes.push_back(node);
	layer_nodes[p_parent].children.push_back(index);
	return index;
}

// The node of a dotted layer name (`framework.base`) below p_parent, made on first mention.
int StyleEngine::Impl::layer_path(int p_parent, const String &p_dotted) {
	int node = p_parent;
	const Vector<String> parts = p_dotted.split(".");
	for (const String &part : parts) {
		node = layer_find_or_add(node, StringName(part));
	}
	return node;
}

// Flattens the tree of layers into cascade order: a layer's sub-layers in order, then the layer's own rules; unlayered last of all.
void StyleEngine::Impl::compute_layer_ranks() {
	layer_rank.resize(layer_nodes.size());
	layer_rank[0] = 255;
	int counter = 1;
	LocalVector<int> stack; // Iterative post-order walk: (node, next child) pairs.
	LocalVector<int> next_child;
	stack.push_back(0);
	next_child.push_back(0);
	while (!stack.is_empty()) {
		const int node = stack[stack.size() - 1];
		int &nc = next_child[next_child.size() - 1];
		if (nc < (int)layer_nodes[node].children.size()) {
			const int child = layer_nodes[node].children[nc++];
			stack.push_back(child);
			next_child.push_back(0);
			continue;
		}
		if (node != 0) {
			layer_rank[node] = (uint8_t)MIN(counter, 254);
			counter++;
		}
		stack.resize(stack.size() - 1);
		next_child.resize(next_child.size() - 1);
	}
}

// Whether p_node is in a scope of p_set's innermost @scope for the selector, and the distance (in generations) to the scoping
// root it is matched against; the outer scopes only have to contain the element.
bool StyleEngine::Impl::scoped_match(const Dom &p_dom, NodeId p_node, const Selector &p_selector, const DeclSet &p_set, uint32_t &r_distance) const {
	auto in_scope = [&](const ScopeInfo &p_scope, const Selector *p_selector_or_null, uint32_t &r_hops) {
		uint32_t hops = 0;
		for (NodeId root = p_node; root != INVALID_NODE && p_dom.get(root).type == NODE_ELEMENT; root = p_dom.get(root).parent, hops++) {
			const bool is_root = p_scope.start ? css_selector_list_matches(*p_scope.start, p_dom, root) : p_dom.get(root).parent == 0;
			if (!is_root) {
				continue;
			}
			if (p_scope.end) {
				bool limited = false;
				for (NodeId x = p_node; x != root; x = p_dom.get(x).parent) {
					if (css_selector_list_matches(*p_scope.end, p_dom, x, root)) {
						limited = true;
						break;
					}
				}
				if (limited) {
					continue;
				}
			}
			if (!p_selector_or_null || css_selector_matches(*p_selector_or_null, p_dom, p_node, root)) {
				r_hops = hops;
				return true;
			}
		}
		return false;
	};
	for (uint32_t i = 0; i + 1 < p_set.scope_conds.size(); i++) {
		uint32_t unused = 0;
		if (!in_scope(scopes[p_set.scope_conds[i]], nullptr, unused)) {
			return false;
		}
	}
	return in_scope(scopes[p_set.scope_conds[p_set.scope_conds.size() - 1]], &p_selector, r_distance);
}

namespace {

// Whether anything styled or indexed while it lives was computed from the viewport's size (see Impl::viewport_dependent). The reads an
// element's own computation notes (ElementReadScope) and the ones an index build sorts out for itself (p_units false) are not counted
// against it: what is left was read where nothing knows which element depends on it.
template <typename T>
struct ViewportReadWatch {
	T &impl;
	const uint32_t before = css_viewport_read_count();
	const uint32_t height_before = css_viewport_height_read_count();
	const uint32_t tracked_before;
	const bool units;
	explicit ViewportReadWatch(T &p_impl, bool p_units = true) :
			impl(p_impl), tracked_before(p_impl.tracked_viewport_reads), units(p_units) {}
	~ViewportReadWatch() {
		const uint32_t reads = css_viewport_read_count() - before;
		if (units) {
			if (reads > impl.tracked_viewport_reads - tracked_before) {
				impl.viewport_dependent = true;
			}
		} else {
			impl.tracked_viewport_reads += reads;
		}
		if (css_viewport_height_read_count() != height_before) {
			impl.viewport_height_dependent = true;
		}
	}
};

// The reads the computation of one element's style makes: it is a reader of the viewport (its slot says so), and the update's watch
// leaves them out.
template <typename T>
struct ElementReadScope {
	T &impl;
	bool &reads;
	const uint32_t before = css_viewport_read_count();
	ElementReadScope(T &p_impl, bool &r_reads) :
			impl(p_impl), reads(r_reads) {}
	~ElementReadScope() {
		const uint32_t n = css_viewport_read_count() - before;
		if (n != 0) {
			reads = true;
			impl.tracked_viewport_reads += n;
		}
	}
};

} // namespace

void StyleEngine::Impl::rebuild_index() {
	ViewportReadWatch<Impl> watch(*this, false);
	const uint32_t index_reads_before = css_viewport_read_count();
	validation_viewport_reads = 0;
	media_reads_of_index = 0;
	media_checks.clear();
	index_builds++;
	drop_shared_index();
	ix.clear();
	ua_index = nullptr;
	index_saw_media = false;
	keyframes.clear();
	keyframes_epoch++;
	position_try.clear();
	font_faces.clear();
	registered.clear();
	registered_epoch++;
	counter_styles.clear();
	for (int i = 0; i < PSEUDO_ELEMENT_COUNT; i++) {
		has_pseudo_rules[i] = false;
	}
	has_ancestor_deps = false;
	has_structural_from_end = false;
	has_structural_nonsubject = false;
	has_inherit_keyword = false;
	memset(important_props, 0, sizeof(important_props));
	important_logical = false;
	inherit_known = 0;
	has_attr_function = false;
	fp_reset();
	container_conditions.clear();
	container_stack.clear();
	has_container_rules = false;
	view_transition_navigation = false;
	view_transition_types.clear();
	has_container_pseudo_rules = false;
	has_cq_units = false;
	custom_cq = false;
	ix.inv_class.clear();
	ix.inv_id.clear();
	ix.inv_attr.clear();
	inv_class_any = inv_id_any = inv_attr_any = 0;
	inv_class_union = inv_id_union = 0;
	inv_state_descendants = inv_state_siblings = 0;
	ix.state_sets.clear();
	ix.has_entries.clear();
	has_has_selectors = false;
	layer_nodes.clear();
	layer_nodes.push_back(LayerNode());
	layer_rank.clear();
	current_layer = 0;
	anonymous_layers = 0;
	scopes.clear();
	scope_stack.clear();
	starting_depth = 0;
	has_starting_rules = false;
	has_author_starting_rules = false;
	// Author declarations number from 256 up: a presentational hint ranks below every one of them by its small index.
	next_seq = 256;
	flush_lazy_style_text(); // the attributes a typed write left unmade say what the entries say, and the entries go
	inline_cache.clear();
	hint_cache.clear();
	forget_shared_styles();
	if (ua_enabled && share_ua_index) {
		ua_index = shared_ua_index(quirks_mode);
	}
	if (!(share_author_index && author_index_cacheable() && adopt_cached_index())) {
		// (no other view has indexed these sheets: this one does, and keeps what it made for the views that follow)
		if (ua_enabled) {
			if (ua_index) {
				adopt_ua_index(*ua_index);
			} else {
				register_sheet(shared_ua_sheet(false), ORIGIN_USER_AGENT, false, String(), nullptr);
				if (quirks_mode) {
					register_sheet(shared_ua_sheet(true), ORIGIN_USER_AGENT, false, String(), nullptr);
				}
			}
		}
		confine_groups.clear();
		for (const StyleSheetEntry &e : sheets) {
			current_confine = e.confine_tag;
			if (e.confine_tag != StringName() && String(e.confine_tag).begins_with("#")) {
				confine_groups[e.confine_tag] = e.confine_tags;
			}
			register_sheet(e.sheet, e.origin, e.in_layer, e.layer, &e.declare_layers, &e.import_rules);
			current_confine = StringName();
		}
		compute_layer_ranks();
		finalize_rule_index(ix.rules, quirks_mode);
		if (prepared_values_enabled && prepare_hint >= prepare_min_elements) {
			prepare_rule_values(ix.rules, quirks_mode); // (before it is published: the views that adopt it read the typed values too)
		}
		if (share_author_index && author_index_cacheable() && css_viewport_read_count() - index_reads_before <= validation_viewport_reads) {
			publish_index();
		}
	}
	for (const KeyValue<StringName, RegisteredProperty> &kv : script_registered) {
		registered[kv.key] = kv.value;
	}
	const uint32_t index_reads = css_viewport_read_count() - index_reads_before;
	if (index_reads > validation_viewport_reads + media_reads_of_index) {
		// Something besides the checking of values and the media queries read the size (a keyframe or a registered value made with it):
		// nothing says which element holds it, so a resize makes the index and every style again.
		index_viewport_dependent = true;
		viewport_dependent = true;
	}
	if (media_reads_of_index != 0) {
		media_viewport_dependent = true;
	}
	index_valid = true;
}

void StyleEngine::Impl::release_shared_index(SharedIndex *p_index) {
	if (p_index->refs.decrement() == 0) {
		memdelete(p_index);
	}
}

void StyleEngine::Impl::drop_shared_index() {
	if (shared_index) {
		release_shared_index(shared_index);
		shared_index = nullptr;
	}
}

// Whether the sheets of this view are ones whose index another view can use: each is a file (a path to key it by, a revision that moves
// when it changes), taken whole (no layer, no @import condition) and nothing besides them is in the index but the user-agent sheet.
bool StyleEngine::Impl::author_index_cacheable() const {
	for (const StyleSheetEntry &e : sheets) {
		if (!e.sheet || e.sheet->revision == 0 || (e.sheet->source_path.is_empty() && !e.sheet->shared_text) || e.confine_tag != StringName() || e.in_layer || !e.declare_layers.is_empty() || !e.import_rules.is_empty()) {
			return false;
		}
	}
	return true;
}

// The page's path, when a sheet of this view resolves its url()s against it (a shared index is one for each such path).
String StyleEngine::Impl::shared_index_base_path() const {
	for (const StyleSheetEntry &e : sheets) {
		if (e.sheet && e.sheet->source_path.is_empty()) {
			return base_path;
		}
	}
	return String();
}

// Takes the index of the same sheets that a view made before, when there is one: this view then holds the tables and rules of it, and
// copies the few small things that registering would have left in its own members.
bool StyleEngine::Impl::adopt_cached_index() {
	SharedIndex *found = nullptr;
	{
		MutexLock lock(shared_index_mutex);
		for (uint32_t i = 0; i < shared_indexes.size();) {
			SharedIndex *c = shared_indexes[i];
			bool stale = false, same = c->key.size() == sheets.size() && c->quirks == quirks_mode && c->ua_enabled == ua_enabled && c->ua == ua_index && c->base_path == shared_index_base_path();
			for (uint32_t k = 0; k < c->key.size(); k++) {
				const SharedIndex::KeySheet &key = c->key[k];
				stale = stale || key.revision != key.sheet->revision; // (the sheet was parsed again: nobody will ask for this one)
				same = same && k < (uint32_t)sheets.size() && key.sheet == sheets[k].sheet && key.revision == sheets[k].sheet->revision && key.origin == sheets[k].origin && key.path == sheets[k].sheet->source_path;
			}
			if (stale) {
				release_shared_index(c);
				shared_indexes.remove_at(i);
				continue;
			}
			if (same) {
				found = c;
				found->refs.increment();
				break;
			}
			i++;
		}
	}
	if (!found) {
		return false;
	}
	shared_index_hits.increment();
	shared_index = found;
	const SharedIndex &p = *found;
	for (int i = 0; i < PSEUDO_ELEMENT_COUNT; i++) {
		has_pseudo_rules[i] = p.has_pseudo_rules[i];
	}
	has_ancestor_deps = p.has_ancestor_deps;
	has_structural_from_end = p.has_structural_from_end;
	has_structural_nonsubject = p.has_structural_nonsubject;
	has_inherit_keyword = p.has_inherit_keyword;
	memcpy(important_props, p.important_props, sizeof(important_props));
	important_logical = p.important_logical;
	inherit_known = p.inherit_known;
	has_attr_function = p.has_attr_function;
	has_starting_rules = p.has_starting_rules;
	has_author_starting_rules = p.has_author_starting_rules;
	has_cq_units = p.has_cq_units;
	custom_cq = p.custom_cq;
	next_seq = p.next_seq;
	fp_ok = p.fp_ok;
	fp_state_mask = p.fp_state_mask;
	inv_class_any = p.inv_class_any;
	inv_id_any = p.inv_id_any;
	inv_attr_any = p.inv_attr_any;
	inv_class_union = p.inv_class_union;
	inv_id_union = p.inv_id_union;
	inv_state_descendants = p.inv_state_descendants;
	inv_state_siblings = p.inv_state_siblings;
	has_has_selectors = p.has_has_selectors;
	keyframes = p.keyframes;
	keyframes_epoch++;
	position_try = p.position_try;
	font_faces = p.font_faces;
	registered = p.registered;
	compute_layer_ranks(); // (one node: the unlayered one)
	return true;
}

// Keeps what this view registered for the views that link the same sheets, and reads it from there itself from now on, unless the
// sheets turned out to hold something the index depends on the view for.
void StyleEngine::Impl::publish_index() {
	const bool independent = !index_saw_media && layer_nodes.size() == 1 && scopes.is_empty() && container_conditions.is_empty() && !has_container_rules && !has_container_pseudo_rules && view_transition_types.is_empty() && !view_transition_navigation && counter_styles.is_empty();
	if (!independent) {
		return;
	}
	SharedIndex *p = memnew(SharedIndex);
	p->quirks = quirks_mode;
	p->ua_enabled = ua_enabled;
	p->ua = ua_index;
	for (const StyleSheetEntry &e : sheets) {
		SharedIndex::KeySheet k;
		k.sheet = e.sheet;
		k.revision = e.sheet->revision;
		k.path = e.sheet->source_path;
		k.origin = e.origin;
		p->key.push_back(k);
	}
	p->base_path = shared_index_base_path();
	p->tables = ix;
	// A sheet without a path resolves its url()s against the page's: the index keeps a copy, as it outlives the view that made it.
	for (DeclSet &set : p->tables.rules.sets) {
		for (ExpandedDecl &d : set.decls) {
			if (d.base_path == &base_path) {
				d.base_path = &p->base_path;
			}
		}
	}
	for (int i = 0; i < PSEUDO_ELEMENT_COUNT; i++) {
		p->has_pseudo_rules[i] = has_pseudo_rules[i];
	}
	p->has_ancestor_deps = has_ancestor_deps;
	p->has_structural_from_end = has_structural_from_end;
	p->has_structural_nonsubject = has_structural_nonsubject;
	p->has_inherit_keyword = has_inherit_keyword;
	memcpy(p->important_props, important_props, sizeof(important_props));
	p->important_logical = important_logical;
	p->inherit_known = inherit_known;
	p->has_attr_function = has_attr_function;
	p->has_starting_rules = has_starting_rules;
	p->has_author_starting_rules = has_author_starting_rules;
	p->has_cq_units = has_cq_units;
	p->custom_cq = custom_cq;
	p->next_seq = next_seq;
	p->fp_ok = fp_ok;
	p->fp_state_mask = fp_state_mask;
	p->inv_class_any = inv_class_any;
	p->inv_id_any = inv_id_any;
	p->inv_attr_any = inv_attr_any;
	p->inv_class_union = inv_class_union;
	p->inv_id_union = inv_id_union;
	p->inv_state_descendants = inv_state_descendants;
	p->inv_state_siblings = inv_state_siblings;
	p->has_has_selectors = has_has_selectors;
	p->keyframes = keyframes;
	p->position_try = position_try;
	p->font_faces = font_faces;
	p->registered = registered; // (script_registered is not in it yet)
	p->refs.set(2); // the cache's and this view's
	shared_index_builds.increment();
	{
		MutexLock lock(shared_index_mutex);
		if (shared_indexes.size() >= MAX_SHARED_INDEXES) {
			release_shared_index(shared_indexes[0]); // (the oldest: what is still in use is made again)
			shared_indexes.remove_at(0);
		}
		shared_indexes.push_back(p);
	}
	shared_index = p;
	ix.clear();
}

// The state the user-agent rules leave in the view's tables, taken over from the shared index instead of registering them again
// (the order is rebuild_index()'s: every table was cleared, the author's sheets come next and add to them).
void StyleEngine::Impl::adopt_ua_index(const UaIndex &p_index) {
	for (int i = 0; i < PSEUDO_ELEMENT_COUNT; i++) {
		has_pseudo_rules[i] = p_index.has_pseudo_rules[i];
	}
	has_ancestor_deps = p_index.has_ancestor_deps;
	has_structural_from_end = p_index.has_structural_from_end;
	has_structural_nonsubject = p_index.has_structural_nonsubject;
	has_inherit_keyword = p_index.has_inherit_keyword;
	memcpy(important_props, p_index.important_props, sizeof(important_props));
	important_logical = p_index.important_logical;
	inherit_known = p_index.inherit_known;
	has_attr_function = p_index.has_attr_function;
	has_starting_rules = p_index.has_starting_rules;
	has_author_starting_rules = p_index.has_author_starting_rules;
	has_cq_units = p_index.has_cq_units;
	custom_cq = p_index.custom_cq;
	next_seq = p_index.next_seq;
	fp_ok = p_index.fp_ok;
	ix.fp_classes = p_index.fp_classes;
	ix.fp_ids = p_index.fp_ids;
	fp_state_mask = p_index.fp_state_mask;
	ix.fp_leaves = p_index.fp_leaves;
	ix.fp_leaf_index = p_index.fp_leaf_index;
	ix.fp_leaves_by_tag = p_index.fp_leaves_by_tag;
	ix.fp_leaves_any = p_index.fp_leaves_any;
	ix.fp_leaves_by_attribute = p_index.fp_leaves_by_attribute;
	ix.inv_class = p_index.inv_class;
	ix.inv_id = p_index.inv_id;
	ix.inv_attr = p_index.inv_attr;
	inv_class_any = p_index.inv_class_any;
	inv_id_any = p_index.inv_id_any;
	inv_attr_any = p_index.inv_attr_any;
	inv_class_union = p_index.inv_class_union;
	inv_id_union = p_index.inv_id_union;
	inv_state_descendants = p_index.inv_state_descendants;
	inv_state_siblings = p_index.inv_state_siblings;
	ix.state_sets = p_index.state_sets;
	ix.has_entries = p_index.has_entries;
	has_has_selectors = p_index.has_has_selectors;
}

// Registers the user-agent sheet (and the quirks sheet) into a scratch engine, as rebuild_index() does for a view, and keeps what that
// made. Null when the sheet does anything the scratch engine cannot stand for the views (see UaIndex): the views then register it
// themselves.
StyleEngine::Impl::UaIndex *StyleEngine::Impl::build_ua_index_of(bool p_quirks, const CssStyleSheetData *p_sheet, const CssStyleSheetData *p_quirks_sheet) {
	Impl *scratch = memnew(Impl);
	scratch->building_ua_index = true;
	scratch->quirks_mode = p_quirks;
	scratch->layer_nodes.push_back(LayerNode());
	scratch->next_seq = 256;
	scratch->fp_reset();
	const uint32_t viewport_reads = css_viewport_read_count();
	scratch->register_sheet(p_sheet, ORIGIN_USER_AGENT, false, String(), nullptr);
	if (p_quirks) {
		scratch->register_sheet(p_quirks_sheet, ORIGIN_USER_AGENT, false, String(), nullptr);
	}
	const bool independent = css_viewport_read_count() == viewport_reads && scratch->layer_nodes.size() == 1 && scratch->scopes.is_empty() && scratch->container_conditions.is_empty() && !scratch->has_container_rules && !scratch->has_container_pseudo_rules && scratch->keyframes.is_empty() && scratch->position_try.is_empty() && scratch->font_faces.is_empty() && scratch->registered.is_empty() && scratch->counter_styles.is_empty() && scratch->view_transition_types.is_empty() && !scratch->view_transition_navigation;
	if (!independent) {
		ERR_PRINT("The user-agent style sheet depends on its view: it is not shared.");
		memdelete(scratch);
		return nullptr;
	}
	UaIndex *u = memnew(UaIndex);
	u->rules = scratch->ix.rules;
	for (int i = 0; i < PSEUDO_ELEMENT_COUNT; i++) {
		u->has_pseudo_rules[i] = scratch->has_pseudo_rules[i];
	}
	u->has_ancestor_deps = scratch->has_ancestor_deps;
	u->has_structural_from_end = scratch->has_structural_from_end;
	u->has_structural_nonsubject = scratch->has_structural_nonsubject;
	u->has_inherit_keyword = scratch->has_inherit_keyword;
	memcpy(u->important_props, scratch->important_props, sizeof(important_props));
	u->important_logical = scratch->important_logical;
	u->inherit_known = scratch->inherit_known;
	u->has_attr_function = scratch->has_attr_function;
	u->has_starting_rules = scratch->has_starting_rules;
	u->has_author_starting_rules = scratch->has_author_starting_rules;
	u->has_cq_units = scratch->has_cq_units;
	u->custom_cq = scratch->custom_cq;
	u->next_seq = scratch->next_seq;
	u->fp_ok = scratch->fp_ok;
	u->fp_classes = scratch->ix.fp_classes;
	u->fp_ids = scratch->ix.fp_ids;
	u->fp_state_mask = scratch->fp_state_mask;
	u->fp_leaves = scratch->ix.fp_leaves;
	u->fp_leaf_index = scratch->ix.fp_leaf_index;
	u->fp_leaves_by_tag = scratch->ix.fp_leaves_by_tag;
	u->fp_leaves_any = scratch->ix.fp_leaves_any;
	u->fp_leaves_by_attribute = scratch->ix.fp_leaves_by_attribute;
	u->inv_class = scratch->ix.inv_class;
	u->inv_id = scratch->ix.inv_id;
	u->inv_attr = scratch->ix.inv_attr;
	u->inv_class_any = scratch->inv_class_any;
	u->inv_id_any = scratch->inv_id_any;
	u->inv_attr_any = scratch->inv_attr_any;
	u->inv_class_union = scratch->inv_class_union;
	u->inv_id_union = scratch->inv_id_union;
	u->inv_state_descendants = scratch->inv_state_descendants;
	u->inv_state_siblings = scratch->inv_state_siblings;
	u->state_sets = scratch->ix.state_sets;
	u->has_entries = scratch->ix.has_entries;
	u->has_has_selectors = scratch->has_has_selectors;
	memdelete(scratch);
	return u;
}

StyleEngine::Impl::UaIndex *StyleEngine::Impl::build_ua_index(bool p_quirks) {
	const CssStyleSheetData *sheet = shared_ua_sheet(false);
	const CssStyleSheetData *quirks_sheet = p_quirks ? shared_ua_sheet(true) : nullptr;
	{
		// (the sheets came from the snapshot, which made the index with them)
		MutexLock lock(ua_sheet_mutex);
		UaIndex *&made = ua_snapshot_index[p_quirks ? 1 : 0];
		if (made) {
			UaIndex *taken = made;
			made = nullptr;
			return taken;
		}
	}
	return build_ua_index_of(p_quirks, sheet, quirks_sheet);
}

const StyleEngine::Impl::UaIndex *StyleEngine::Impl::shared_ua_index(bool p_quirks) {
	MutexLock lock(ua_index_mutex);
	const int slot = p_quirks ? 1 : 0;
	if (!ua_index_built[slot]) {
		ua_index_built[slot] = true; // (a sheet that cannot be shared is not tried again)
		UaIndex *made = build_ua_index(p_quirks);
		ua_index_shared[slot] = made;
		if (made) {
			finalize_rule_index(made->rules, p_quirks); // (the keyed lists are not part of the snapshot either)
			// What the sheet's selectors read of their subjects (not part of the snapshot: made from the rules it holds).
			for (const IndexedSelector &is : made->rules.selectors) {
				if (is.selector) {
					collect_style_reads(*is.selector, p_quirks, made->reads);
				}
			}
		}
	}
	return ua_index_shared[slot];
}

void StyleEngine::Impl::drop_edited_sheets() {
	const uint64_t revisions = css_sheet_revisions.get();
	if (revisions == sheet_revisions_seen) {
		return; // No sheet anywhere was parsed since these were last looked at (task 998: this runs on every update of every view).
	}
	sheet_revisions_seen = revisions;
	FixedWork::sheet_checks++;
	bool edited = false;
	for (const StyleSheetEntry &e : std::as_const(sheets)) {
		edited = edited || (e.sheet && e.revision != 0 && e.sheet->revision != e.revision);
	}
	if (!edited) {
		return;
	}
	Vector<StyleSheetEntry> kept;
	for (const StyleSheetEntry &e : std::as_const(sheets)) {
		if (e.sheet && e.revision != 0 && e.sheet->revision != e.revision) {
			continue;
		}
		if (!e.import_rules.is_empty()) {
			continue;
		}
		kept.push_back(e);
	}
	sheets = kept;
	index_valid = false;
	style_serial++;
}

// Makes the keyed lists of an index (RuleIndex::alt_by_*, universal_rest, pe_by_*) from the selectors it holds.
void StyleEngine::Impl::finalize_rule_index(RuleIndex &r_index, bool p_quirks) {
	r_index.keyed.reset();
	RuleIndex::Keyed &keyed = r_index.keyed.make();
	keyed.alt_by_id.clear();
	keyed.alt_by_class.clear();
	keyed.alt_by_tag.clear();
	keyed.alt_by_attr.clear();
	keyed.universal_rest.clear();
	keyed.pe_by_id.clear();
	keyed.pe_by_class.clear();
	keyed.pe_by_tag.clear();
	keyed.pe_by_attr.clear();
	keyed.pe_universal = RuleIndex::KeyedList();
	auto lowered = [&](const StringName &p_name) {
		return p_quirks ? StringName(String(p_name).to_lower()) : p_name;
	};
	auto place = [&](int p_si, bool p_pseudo) {
		const IndexedSelector &is = r_index.selectors[p_si];
		const uint32_t bit = p_pseudo ? 1u << is.pseudo : 0;
		LocalVector<SubjectKey> keys;
		if (is.selector && !is.selector->compounds.is_empty()) {
			compound_subject_keys(is.selector->compounds.back(), true, keys);
		}
		if (keys.is_empty()) {
			if (p_pseudo) {
				keyed.pe_universal.list.push_back(p_si);
				keyed.pe_universal.pseudo_mask |= bit;
			} else {
				keyed.universal_rest.push_back(p_si);
			}
			return;
		}
		for (uint32_t k = 0; k < keys.size(); k++) {
			bool duplicate = false;
			for (uint32_t j = 0; j < k; j++) {
				duplicate = duplicate || (keys[j].type == keys[k].type && keys[j].name == keys[k].name);
			}
			if (duplicate) {
				continue;
			}
			HashMap<StringName, RuleIndex::KeyedList> *map = nullptr;
			StringName name = keys[k].name;
			switch (keys[k].type) {
				case SEL_ID:
					map = p_pseudo ? &keyed.pe_by_id : &keyed.alt_by_id;
					name = lowered(name);
					break;
				case SEL_CLASS:
					map = p_pseudo ? &keyed.pe_by_class : &keyed.alt_by_class;
					name = lowered(name);
					break;
				case SEL_ATTRIBUTE:
					map = p_pseudo ? &keyed.pe_by_attr : &keyed.alt_by_attr;
					break;
				default:
					map = p_pseudo ? &keyed.pe_by_tag : &keyed.alt_by_tag;
					break;
			}
			RuleIndex::KeyedList &kl = (*map)[name];
			kl.list.push_back(p_si);
			kl.pseudo_mask |= bit;
		}
	};
	for (const int si : r_index.universal) {
		place(si, false);
	}
	for (int pe = 0; pe < PSEUDO_ELEMENT_COUNT; pe++) {
		for (const int si : r_index.pseudo_selectors[pe]) {
			place(si, true);
		}
	}
	SiblingReads &sibling = r_index.sibling.make();
	sibling = SiblingReads();
	sibling.unkeyed = 0;
	sibling.any = 0;
	sibling.quirks = p_quirks;
	collect_rule_sibling_reads(r_index, p_quirks, sibling);
	r_index.finalized = true;
}

// The text a declaration's value is looked up by in the banks: its property and its tokens.
static String prepared_value_key(CssProp p_prop, const CssTokenList &p_value) {
	String key = String::num_int64(p_prop) + "|";
	for (const CssToken &t : p_value) {
		key += (char32_t)('A' + (int)t.type);
		key += t.value;
		if (t.type == CSS_TOKEN_NUMBER || t.type == CSS_TOKEN_PERCENTAGE || t.type == CSS_TOKEN_DIMENSION) {
			uint64_t bits = 0;
			memcpy(&bits, &t.number, sizeof(bits));
			key += String::num_uint64(bits, 16);
			key += t.number_is_integer ? "i" : "f";
		}
		key += (char32_t)1;
	}
	return key;
}

// Types the declarations of an index that mean the same to every element (css_value_is_context_free()): each distinct value of a property
// is parsed once into a bank, and the declarations point at it. The cascade then copies the property out of the bank for each element it
// reaches (compute_style()), where it used to parse the tokens again every time.
void StyleEngine::Impl::prepare_rule_values(RuleIndex &r_index, bool p_quirks) {
	r_index.prepared.clear();
	r_index.values_prepared = true;
	// The declarations are pointed at their banks only once every bank is written: a bank takes several properties, one after another, and
	// another view may be reading a shared index.
	LocalVector<Pair<ExpandedDecl *, const ComputedStyle *>> typed;
	for (DeclSet &set : r_index.sets) {
		// (in place: the decls of a shared index are read through pointers, so a copy on write would move them under a reader)
		ExpandedDecl *decls = const_cast<ExpandedDecl *>(set.decls.ptr());
		for (uint32_t i = 0; i < set.decls.size(); i++) {
			ExpandedDecl &d = decls[i];
			d.prepared.store(nullptr);
			if (d.prop >= CSS_PROP_LONGHAND_COUNT || d.has_var || d.revert_layer || d.uses_cq || !css_value_is_context_free((CssProp)d.prop, d.value.ptr(), d.value.size())) {
				continue;
			}
			r_index.prepared.ensure(); // (a page with nothing to type holds no banks)
			const String key = prepared_value_key((CssProp)d.prop, d.value);
			const ComputedStyle *known = nullptr;
			if (r_index.prepared.knows(key, known)) {
				typed.push_back(Pair<ExpandedDecl *, const ComputedStyle *>(&d, known));
				continue;
			}
			ComputedStyle *bank = r_index.prepared.take((CssProp)d.prop);
			if (!bank) {
				continue; // (the banks are full: this one is parsed for each element)
			}
			StyleContext ctx;
			ctx.style = bank;
			ctx.quirks = p_quirks;
			if (!css_apply_longhand((CssProp)d.prop, d.value.ptr(), d.value.size(), ctx)) {
				*bank = css_initial_style(); // (it may have written some of its fields before it gave up)
				r_index.prepared.remember_untyped(key);
				continue;
			}
			r_index.prepared.keep((CssProp)d.prop, key, bank);
			typed.push_back(Pair<ExpandedDecl *, const ComputedStyle *>(&d, bank));
		}
	}
	for (const Pair<ExpandedDecl *, const ComputedStyle *> &t : typed) {
		t.first->prepared.store(t.second);
	}
}

void StyleEngine::Impl::prepare_ua_values(bool p_quirks) {
	MutexLock lock(ua_index_mutex);
	UaIndex *index = ua_index_shared[p_quirks ? 1 : 0];
	if (index && !index->rules.values_prepared) {
		prepare_rule_values(index->rules, p_quirks);
	}
}

// The pseudo-elements an element can have a rule for (one bit each): those of the selectors its id, classes, tag and attributes lead to, and
// of the ones that name nothing. A cascade for a pseudo-element the element cannot have would find none.
uint32_t StyleEngine::Impl::pseudo_candidates_mask(const Dom &p_dom, NodeId p_node) const {
	const Node &n = p_dom.get(p_node);
	const RuleIndex *indexes[2] = { ua_index ? &ua_index->rules : nullptr, &tix().rules };
	uint32_t mask = 0;
	for (const RuleIndex *R : indexes) {
		if (!R) {
			continue;
		}
		if (!R->finalized) {
			return ~0u;
		}
		mask |= R->keyed->pe_universal.pseudo_mask;
		if (n.id != StringName() && !R->keyed->pe_by_id.is_empty()) {
			if (const RuleIndex::KeyedList *kl = R->keyed->pe_by_id.getptr(quirk_name(n.id))) {
				mask |= kl->pseudo_mask;
			}
		}
		if (!R->keyed->pe_by_class.is_empty()) {
			for (const StringName &c : n.classes) {
				if (const RuleIndex::KeyedList *kl = R->keyed->pe_by_class.getptr(quirk_name(c))) {
					mask |= kl->pseudo_mask;
				}
			}
		}
		if (n.tag != StringName() && !R->keyed->pe_by_tag.is_empty()) {
			if (const RuleIndex::KeyedList *kl = R->keyed->pe_by_tag.getptr(n.tag)) {
				mask |= kl->pseudo_mask;
			}
		}
		if (!R->keyed->pe_by_attr.is_empty()) {
			for (const Attribute &a : n.attributes) {
				if (const RuleIndex::KeyedList *kl = R->keyed->pe_by_attr.getptr(a.name)) {
					mask |= kl->pseudo_mask;
				}
			}
		}
	}
	return mask;
}

void StyleEngine::Impl::ensure_index() {
	drop_edited_sheets(); // a sheet edited since set_sheets(): the rules the index points into are gone
	if (!index_valid) {
		rebuild_index();
		// (A list that only added rules for elements that are not there yet restyles nothing: see set_sheets_adding_unmatched().)
		force_full = force_full || quiet_index_serial != style_serial;
		sibling_reads_valid = false;
	}
}

// Tells the Dom which siblings of a child put in or taken out can see it from the rules: made from the selectors of both indexes (a rule in
// a scope reads anything).
void StyleEngine::Impl::apply_sibling_reads(Dom &p_dom) {
	static SafeNumeric<uint64_t> serials;
	if (!sibling_reads_valid) {
		SiblingReads r;
		r.unkeyed = 0;
		r.any = 0;
		r.quirks = quirks_mode;
		const RuleIndex *indexes[2] = { ua_index ? &ua_index->rules : nullptr, &tix().rules };
		for (const RuleIndex *R : indexes) {
			if (!R) {
				continue;
			}
			if (const SiblingReads *own = R->sibling.get()) {
				r.unkeyed |= own->unkeyed;
				for (const KeyValue<StringName, uint8_t> &kv : own->tags) {
					r.tags[kv.key] |= kv.value;
				}
				for (const KeyValue<StringName, uint8_t> &kv : own->classes) {
					r.classes[kv.key] |= kv.value;
				}
				for (const KeyValue<StringName, uint8_t> &kv : own->ids) {
					r.ids[kv.key] |= kv.value;
				}
			} else {
				collect_rule_sibling_reads(*R, quirks_mode, r);
			}
		}
		if (!scopes.is_empty()) {
			r.unkeyed |= SiblingReads::ALL;
		}
		uint8_t any = r.unkeyed;
		for (const KeyValue<StringName, uint8_t> &kv : r.tags) {
			any |= kv.value;
		}
		for (const KeyValue<StringName, uint8_t> &kv : r.classes) {
			any |= kv.value;
		}
		for (const KeyValue<StringName, uint8_t> &kv : r.ids) {
			any |= kv.value;
		}
		r.any = any;
		sibling_reads.make() = r;
		sibling_reads_serial = serials.increment();
		sibling_reads_valid = true;
	}
	if (!p_dom.has_sibling_reads_from(this, sibling_reads_serial)) {
		p_dom.set_sibling_reads(*sibling_reads.get(), this, sibling_reads_serial);
	}
}

const DeclSet *StyleEngine::Impl::get_inline_set(const Dom &p_dom, NodeId p_node) {
	if (p_dom.is_style_text_lazy(p_node)) {
		// A typed write changed the declarations and left the attribute's text to be made when it is read: the entry is the truth.
		const InlineEntry *lazy = inline_cache.getptr(p_node);
		if (lazy && lazy->set.origin == ORIGIN_INLINE) {
			return &lazy->set;
		}
	}
	const String *style = p_dom.get_attribute(p_node, SNAME("style"));
	if (!style || style->is_empty()) {
		if (!inline_cache.is_empty()) {
			inline_cache.erase(p_node);
		}
		return nullptr;
	}
	InlineEntry *e = inline_cache.getptr(p_node);
	if (!e) {
		e = &inline_cache[p_node];
	}
	if (e->source != *style || e->set.origin != ORIGIN_INLINE) {
		e->source = *style;
		e->declarations.clear();
		css_parse_declaration_list(*style, e->declarations);
		e->set = DeclSet();
		e->set.origin = ORIGIN_INLINE;
		for (int i = 0; i < e->declarations.size(); i++) {
			expand_declaration(e->declarations[i], i, &base_path, e->set.decls);
		}
	}
	return &e->set;
}

// The presentational hints of an element (HTML Rendering section): a declaration set made from its attributes, shared by every
// element whose attributes give the same text.
const String &StyleEngine::Impl::hints_text(const Dom &p_dom, NodeId p_node) const {
	if (hint_memo_dom != &p_dom || hint_memo_node != p_node || hint_memo_version != p_dom.get_version()) {
		hint_memo_text = css_presentational_hints(p_dom, p_node);
		hint_memo_dom = &p_dom;
		hint_memo_node = p_node;
		hint_memo_version = p_dom.get_version();
	}
	return hint_memo_text;
}

const DeclSet *StyleEngine::Impl::get_hint_set(const Dom &p_dom, NodeId p_node) {
	const String text = hints_text(p_dom, p_node);
	if (text.is_empty()) {
		return nullptr;
	}
	HashMap<String, DeclSet>::Iterator it = hint_cache.find(text);
	if (!it) {
		Vector<CssDeclaration> declarations;
		css_parse_declaration_list(text, declarations);
		it = hint_cache.insert(text, DeclSet());
		it->value.origin = ORIGIN_PRESENTATIONAL;
		for (int i = 0; i < declarations.size(); i++) {
			expand_declaration(declarations[i], i, &base_path, it->value.decls);
		}
	}
	return &it->value;
}

// ---- Cascade ----

// The cascade order of one declaration (CSS Cascade 6): importance and origin, then element-attached style (inline), then the
// layer (a later layer beats an earlier one and unlayered beats all, reversed for !important), then specificity, then the
// proximity of the @scope root (nearer wins), then source order. A presentational hint is an author declaration of specificity
// zero in a layer below every other author one, ordered below every real author rule (their numbers start at 256).
// Bits: tier 63-61, inline 60, layer 59-52, specificity 51-28 (8 bits each of ids, classes and types), proximity 27-20, order 19-0.
// What `revert-layer` compares: the origin and importance tier and the cascade layer of a declaration, nothing of where in the layer.
// (Element-attached style is in the unlayered layer, so it rolls back with it.)
static uint32_t layer_key(uint64_t p_rank) {
	return (uint32_t(p_rank >> 61) << 8) | uint32_t((p_rank >> 52) & 0xFF);
}

static uint64_t declaration_rank(const ExpandedDecl &d, CascadeOrigin p_origin, uint32_t p_specificity, bool p_inline, uint32_t p_layer_rank, uint32_t p_scope_distance) {
	const bool ua = p_origin == ORIGIN_USER_AGENT;
	const int tier = d.important ? (ua ? 4 : 3) : (ua ? 0 : 1);
	const uint32_t seq = p_origin == ORIGIN_PRESENTATIONAL ? uint32_t(d.decl_index & 0xFF) : d.seq;
	const uint32_t layer = p_origin == ORIGIN_PRESENTATIONAL ? 0 : (d.important ? 255 - p_layer_rank : p_layer_rank);
	const uint32_t spec = (MIN(p_specificity >> 20, 255u) << 16) | (MIN((p_specificity >> 10) & 1023, 255u) << 8) | MIN(p_specificity & 1023, 255u);
	const uint32_t proximity = p_scope_distance == UINT32_MAX ? 0 : 255 - MIN(p_scope_distance, 254u);
	return (uint64_t(tier) << 61) | (uint64_t(p_inline ? 1 : 0) << 60) | (uint64_t(layer & 0xFF) << 52) | (uint64_t(spec) << 28) | (uint64_t(proximity) << 20) | uint64_t(seq & 0xFFFFF);
}

uint64_t StyleEngine::Impl::rank_of(const ExpandedDecl &d, const DeclSet &p_set, uint32_t p_specificity, bool p_inline, uint32_t p_scope_distance) const {
	const uint32_t layer_rank_value = p_set.layer >= 0 && (uint32_t)p_set.layer < layer_rank.size() ? (uint32_t)layer_rank[p_set.layer] : 255u;
	return declaration_rank(d, p_set.origin, p_specificity, p_inline, layer_rank_value, p_scope_distance);
}

void StyleEngine::Impl::consider(CascadeResult &c, const ExpandedDecl &d, const DeclSet *p_set, uint32_t p_specificity, bool p_inline, uint32_t p_scope_distance) {
	bool ua = p_set->origin == ORIGIN_USER_AGENT;
	uint64_t rank = rank_of(d, *p_set, p_specificity, p_inline, p_scope_distance);
	if (d.revert_layer) {
		c.revert_layer_seen = true;
	}
	c.tree_counts |= d.tree_counts;
	if (d.prop == CSS_PROP_CUSTOM) {
		Winner &w = c.custom[d.custom];
		if (!w.decl || rank > w.rank) {
			w.rank = rank;
			w.decl = &d;
			w.set = p_set;
		}
		return;
	}
	auto take = [&](uint16_t p) {
		if (revert_cap_prop == (int)p && layer_key(rank) >= revert_cap_key) {
			return; // rolled back by `revert-layer`
		}
		Winner &w = c.winners[p];
		if (!w.decl) {
			c.touched.push_back(p);
		}
		if (!w.decl || rank > w.rank) {
			w.rank = rank;
			w.decl = &d;
			w.set = p_set;
		}
		if (ua) {
			Winner &u = c.ua_winners[p];
			if (!u.decl || rank > u.rank) {
				u.rank = rank;
				u.decl = &d;
				u.set = p_set;
			}
		}
	};
	if (d.prop < CSS_PROP_LONGHAND_COUNT) {
		take(d.prop);
	} else if (d.prop < CSS_PROP_COUNT) {
		const CssPropertyInfo &info = css_property_table[d.prop];
		for (int i = 0; i < info.longhand_count; i++) {
			take(css_shorthand_longhands[info.longhand_start + i]);
		}
	}
}

// The parts of a control and the elements inside a select take the control's appearance (a customizable select's options and
// button have its look, and lose it with it).
static bool appearance_follows_parent(const Dom &p_dom, NodeId p_node) {
	const Node &n = p_dom.get(p_node);
	if (n.internal) {
		return true;
	}
	static const StringName option("option"), optgroup("optgroup"), button("button"), selectedcontent("selectedcontent"), select("select");
	if (n.parent == INVALID_NODE) {
		return false;
	}
	const StringName &pt = p_dom.get(n.parent).tag;
	if (n.tag == option || n.tag == optgroup) {
		return pt == select || pt == optgroup;
	}
	if (n.tag == button) {
		return pt == select;
	}
	return n.tag == selectedcontent && pt == button && p_dom.get(n.parent).parent != INVALID_NODE && p_dom.get(p_dom.get(n.parent).parent).tag == select;
}

static bool author_wins(const CascadeResult &p_cr, CssProp p_prop) {
	const Winner &w = p_cr.winners[p_prop];
	return w.decl && w.set && w.set->origin != ORIGIN_USER_AGENT;
}

static void note_outline_shape_authors(const CascadeResult &p_cr, ComputedStyle &r_style) {
	static const CssProp border[] = {
		CSS_PROP_BORDER_TOP_WIDTH,
		CSS_PROP_BORDER_RIGHT_WIDTH,
		CSS_PROP_BORDER_BOTTOM_WIDTH,
		CSS_PROP_BORDER_LEFT_WIDTH,
		CSS_PROP_BORDER_TOP_STYLE,
		CSS_PROP_BORDER_RIGHT_STYLE,
		CSS_PROP_BORDER_BOTTOM_STYLE,
		CSS_PROP_BORDER_LEFT_STYLE,
		CSS_PROP_BORDER_TOP_COLOR,
		CSS_PROP_BORDER_RIGHT_COLOR,
		CSS_PROP_BORDER_BOTTOM_COLOR,
		CSS_PROP_BORDER_LEFT_COLOR,
		CSS_PROP_BORDER_IMAGE_SOURCE,
	};
	for (CssProp p : border) {
		r_style.outline_author_border = r_style.outline_author_border || author_wins(p_cr, p);
	}
	r_style.outline_author_radius = author_wins(p_cr, CSS_PROP_BORDER_TOP_LEFT_RADIUS) || author_wins(p_cr, CSS_PROP_BORDER_TOP_RIGHT_RADIUS) || author_wins(p_cr, CSS_PROP_BORDER_BOTTOM_RIGHT_RADIUS) || author_wins(p_cr, CSS_PROP_BORDER_BOTTOM_LEFT_RADIUS);
}

// Chrome's theme gives a text field, button, select, textarea, colour well, progress bar or meter up when the author styles its border or
// its background (LayoutTheme::IsControlStyled): the control is then drawn from its CSS, the UA sheet's own border and background.
// Buttons and the colour well also give up on a border-radius, text fields and selects on a box-shadow. Checkboxes, radio buttons, ranges
// and file inputs keep their native look whatever the author says short of `appearance: none`.
static bool author_styled_control(const Dom &p_dom, NodeId p_node, const CascadeResult &p_cr) {
	const Node &n = p_dom.get(p_node);
	if (n.internal) {
		return false;
	}
	static const StringName input("input"), button("button"), textarea("textarea"), select("select"), progress("progress"), meter("meter");
	enum { NONE,
		TEXT,
		BUTTON,
		BAR } kind = NONE;
	if (n.tag == input) {
		const String *t = p_dom.get_attribute(p_node, SNAME("type"));
		const String type = t ? t->strip_edges().to_lower() : String();
		if (type == "button" || type == "submit" || type == "reset" || type == "color") {
			kind = BUTTON;
		} else if (!(type == "checkbox" || type == "radio" || type == "range" || type == "file" || type == "image" || type == "hidden")) {
			kind = TEXT;
		}
	} else if (n.tag == button) {
		kind = BUTTON;
	} else if (n.tag == textarea || n.tag == select) {
		kind = TEXT;
	} else if (n.tag == progress || n.tag == meter) {
		kind = BAR;
	}
	if (kind == NONE) {
		return false;
	}
	static const CssProp props[] = {
		CSS_PROP_BACKGROUND_COLOR,
		CSS_PROP_BACKGROUND_IMAGE,
		CSS_PROP_BACKGROUND_POSITION_X,
		CSS_PROP_BACKGROUND_POSITION_Y,
		CSS_PROP_BACKGROUND_SIZE,
		CSS_PROP_BACKGROUND_REPEAT,
		CSS_PROP_BACKGROUND_ORIGIN,
		CSS_PROP_BACKGROUND_CLIP,
		CSS_PROP_BACKGROUND_ATTACHMENT,
		CSS_PROP_BORDER_TOP_WIDTH,
		CSS_PROP_BORDER_RIGHT_WIDTH,
		CSS_PROP_BORDER_BOTTOM_WIDTH,
		CSS_PROP_BORDER_LEFT_WIDTH,
		CSS_PROP_BORDER_TOP_STYLE,
		CSS_PROP_BORDER_RIGHT_STYLE,
		CSS_PROP_BORDER_BOTTOM_STYLE,
		CSS_PROP_BORDER_LEFT_STYLE,
		CSS_PROP_BORDER_TOP_COLOR,
		CSS_PROP_BORDER_RIGHT_COLOR,
		CSS_PROP_BORDER_BOTTOM_COLOR,
		CSS_PROP_BORDER_LEFT_COLOR,
		CSS_PROP_BORDER_IMAGE_SOURCE,
		CSS_PROP_BORDER_IMAGE_SLICE,
		CSS_PROP_BORDER_IMAGE_WIDTH,
		CSS_PROP_BORDER_IMAGE_OUTSET,
		CSS_PROP_BORDER_IMAGE_REPEAT,
	};
	const auto author = [&](CssProp p_prop) {
		const Winner &w = p_cr.winners[p_prop];
		return w.decl && w.set && w.set->origin != ORIGIN_USER_AGENT;
	};
	for (CssProp p : props) {
		if (author(p)) {
			return true;
		}
	}
	if (kind == BUTTON) {
		return author(CSS_PROP_BORDER_TOP_LEFT_RADIUS) || author(CSS_PROP_BORDER_TOP_RIGHT_RADIUS) || author(CSS_PROP_BORDER_BOTTOM_RIGHT_RADIUS) || author(CSS_PROP_BORDER_BOTTOM_LEFT_RADIUS);
	}
	return kind == TEXT && author(CSS_PROP_BOX_SHADOW);
}

// Whether p_node is, or is inside, a confined mod's element with the tag p_tag.
static bool inside_component(const Dom &p_dom, NodeId p_node, const StringName &p_tag) {
	for (NodeId n = p_node; n != INVALID_NODE; n = p_dom.get(n).parent) {
		const Node &node = p_dom.get(n);
		if (node.tag == p_tag && (node.mod_box || node.inert)) {
			return true;
		}
	}
	return false;
}

// Whether p_node is inside a confined mod's element with one of the mod's tags.
static bool inside_components(const Dom &p_dom, NodeId p_node, const Vector<StringName> &p_tags) {
	for (NodeId n = p_node; n != INVALID_NODE; n = p_dom.get(n).parent) {
		const Node &node = p_dom.get(n);
		if ((node.mod_box || node.inert) && p_tags.has(node.tag)) {
			return true;
		}
	}
	return false;
}

// The picker of a confined mod's <select> (and of any other control it wrote) is in the top layer, outside the component's box, so
// it is styled by the user agent and the game alone (task 924). Returns the mod's component element when p_node is the picker, inside
// it, or one of the options it shows, else INVALID_NODE.
static NodeId confined_picker_box(const Dom &p_dom, NodeId p_node) {
	static const StringName picker_tag("-godot-pe-picker"), select_tag("select"), option_tag("option"), optgroup_tag("optgroup");
	if (!p_dom.has_mod_boxes) {
		return INVALID_NODE;
	}
	bool in_picker = false;
	NodeId box = INVALID_NODE;
	for (NodeId n = p_node; n != INVALID_NODE; n = p_dom.get(n).parent) {
		const Node &node = p_dom.get(n);
		if (!in_picker) {
			NodeId owner = INVALID_NODE;
			if (node.internal) {
				owner = node.tag == picker_tag ? node.parent : INVALID_NODE;
			} else if ((node.tag == option_tag || node.tag == optgroup_tag) && node.parent != INVALID_NODE && p_dom.get(node.parent).tag == select_tag) {
				// (A list box shows its options in the page, where the component's box holds them.)
				const String *size = p_dom.get_attribute(node.parent, SNAME("size"));
				if (!p_dom.has_attribute(node.parent, SNAME("multiple")) && !(size && size->to_int() > 1)) {
					owner = node.parent;
				}
			}
			in_picker = owner != INVALID_NODE && p_dom.get(owner).inert; // A control the mod wrote, not one the game slotted in.
		} else if (node.mod_box) {
			box = n; // The outermost.
		}
	}
	return box;
}

// The properties a confined mod's own sheet may set on its component's element (task 829): those that change what is in its box and
// how big the box is, none that move it, stack it over its neighbours or paint outside it. A list of what is allowed, so a
// property added later is not until it is put here.
static bool mod_host_longhand(const char *p_name) {
	static const char *const exact[] = { "display", "width", "height", "inline-size", "block-size", "box-sizing", "aspect-ratio", "color", "cursor", "opacity", "visibility", "line-height", "letter-spacing", "word-spacing", "white-space", "white-space-collapse", "word-break", "overflow-wrap", "hyphens", "tab-size", "direction", "writing-mode", "row-gap", "column-gap", "column-count", "column-width", "flex-direction", "flex-wrap", "flex-grow", "flex-shrink", "flex-basis", "align-items", "align-content", "align-self", "justify-items", "justify-content", "justify-self", "quotes", "color-scheme", "accent-color", "caret-color", "user-select", "pointer-events" };
	static const char *const prefixes[] = { "padding", "border", "background", "font", "text-", "overflow-", "grid-template", "grid-auto", "list-style", "column-rule", "scrollbar-" };
	for (const char *name : exact) {
		if (strcmp(p_name, name) == 0) {
			return true;
		}
	}
	if (strcmp(p_name, "border-image-outset") == 0) {
		return false;
	}
	for (const char *prefix : prefixes) {
		if (strncmp(p_name, prefix, strlen(prefix)) == 0) {
			return true;
		}
	}
	return false;
}

// The game's max-width and max-height on a confined mod's component element are limits of its border box (task 924): the mod sets
// no min- or max- size there, and its padding and borders are cut to fit inside the maximum.
static void hold_mod_box_to_maximum(ComputedStyle &r_style) {
	const Length *const limits[2] = { &r_style.max_width, &r_style.max_height };
	if (limits[0]->kind == Length::NONE && limits[1]->kind == Length::NONE) {
		return;
	}
	r_style.box_sizing = BOX_SIZING_BORDER_BOX;
	static const int sides[2][2] = { { 3, 1 }, { 0, 2 } }; // left and right, top and bottom
	for (int axis = 0; axis < 2; axis++) {
		if (limits[axis]->kind == Length::NONE) {
			continue;
		}
		const bool px = limits[axis]->is_fixed() && !limits[axis]->has_percent();
		for (const int side : sides[axis]) {
			// A percentage of the slot's width cannot be compared with the maximum here, so it is dropped.
			if (r_style.padding[side].has_percent()) {
				r_style.padding[side] = Length::make_px(0.0f);
			}
			if (px) {
				const float half = MAX(limits[axis]->px, 0.0f) * 0.5f;
				r_style.border_width[side] = MIN(r_style.border_width[side], half);
				r_style.padding[side].px = MIN(r_style.padding[side].px, half - r_style.border_width[side]);
			}
		}
	}
}

static bool mod_may_set_on_host(uint16_t p_prop) {
	if (p_prop == CSS_PROP_CUSTOM) {
		return true;
	}
	if (p_prop >= CSS_PROP_COUNT) {
		return false;
	}
	const CssPropertyInfo &info = css_property_table[p_prop];
	if (!css_is_shorthand((CssProp)p_prop)) {
		return mod_host_longhand(info.name);
	}
	for (int i = 0; i < info.longhand_count; i++) { // (one with a var(), expanded later)
		if (!mod_host_longhand(css_property_table[css_shorthand_longhands[info.longhand_start + i]].name)) {
			return false;
		}
	}
	return true;
}

void StyleEngine::Impl::collect_matches(const Dom &p_dom, NodeId p_node, PseudoElement p_pseudo, const AncestorFilter *p_filter, CascadeResult &r_out, const ComputedStyle *p_parent, bool p_starting) {
	// The native look of a control (rules with :-godot-native) is left out when its appearance is none, which only the other
	// rules and the author can say: they go first, the native ones after.
	struct NativeMatch {
		const IndexedSelector *selector;
		const DeclSet *set;
		uint32_t distance;
	};
	LocalVector<NativeMatch> native;
	r_out.starting = p_starting;
	const bool mod_picker = unlikely(p_dom.has_mod_boxes) && confined_picker_box(p_dom, p_node) != INVALID_NODE;
	each_match(*this, p_dom, p_node, p_pseudo, p_filter, [&](const IndexedSelector &s, const DeclSet &set, uint32_t p_distance) {
		if (set.starting && !p_starting) {
			return;
		}
		if (unlikely(set.confine_tag != StringName())) {
			const Vector<StringName> *group = confine_groups.getptr(set.confine_tag);
			if (mod_picker || (group ? !inside_components(p_dom, p_node, *group) : !inside_component(p_dom, p_node, set.confine_tag))) {
				return; // a confined mod's rule reaching past its component (`:host ~ *`)
			}
			if (p_pseudo == PSEUDO_ELEMENT_NONE && p_dom.get(p_node).mod_box) {
				for (const ExpandedDecl &d : set.decls) {
					if (mod_may_set_on_host(d.prop)) {
						consider(r_out, d, &set, s.specificity, false, p_distance);
					}
				}
				return;
			}
		}
		if (s.native_mask) {
			native.push_back({ &s, &set, p_distance });
			return;
		}
		for (const ExpandedDecl &d : set.decls) {
			consider(r_out, d, &set, s.specificity, false, p_distance);
		}
	});
	// In a confined mod's picker the mod's `style` and presentational attributes count as little as its sheets (a part the engine
	// made keeps its own inline style, which is where it is placed).
	if (p_pseudo == PSEUDO_ELEMENT_NONE && (!mod_picker || p_dom.get(p_node).internal)) {
		const DeclSet *hints = get_hint_set(p_dom, p_node);
		if (hints) {
			for (const ExpandedDecl &d : hints->decls) {
				consider(r_out, d, hints, 0, false);
			}
		}
		const DeclSet *inl = get_inline_set(p_dom, p_node);
		if (inl) {
			for (const ExpandedDecl &d : inl->decls) {
				consider(r_out, d, inl, 0, true);
			}
		}
	}
	if (!native.is_empty()) {
		int appearance = 0; // 0 auto, 1 none, 2 base-select
		if (appearance_follows_parent(p_dom, p_node) || p_pseudo != PSEUDO_ELEMENT_NONE) {
			appearance = p_parent ? p_parent->appearance : 0;
			// A part the author gives `appearance: none` itself (::-webkit-inner-spin-button { -webkit-appearance: none }) loses its native look
			// alone, the control and its other parts keeping theirs.
			if (appearance == 0 && p_pseudo == PSEUDO_ELEMENT_NONE && p_dom.get(p_node).internal) {
				const Winner &w = r_out.winners[CSS_PROP_APPEARANCE];
				if (w.decl && !w.decl->value.is_empty() && w.decl->value[0].type == CSS_TOKEN_IDENT && css_ascii_eq(w.decl->value[0].value, "none")) {
					appearance = 1;
				}
			}
		} else {
			const Winner &w = r_out.winners[CSS_PROP_APPEARANCE];
			if (w.decl && !w.decl->value.is_empty() && w.decl->value[0].type == CSS_TOKEN_IDENT) {
				if (css_ascii_eq(w.decl->value[0].value, "none")) {
					appearance = 1;
				} else if (css_ascii_eq(w.decl->value[0].value, "base-select") || css_ascii_eq(w.decl->value[0].value, "base")) {
					appearance = 2;
				}
			}
			if (appearance == 0 && p_pseudo == PSEUDO_ELEMENT_NONE && author_styled_control(p_dom, p_node, r_out)) {
				appearance = 3; // auto, but the author's border or background is what draws the control
				r_out.styled_control = true;
			}
		}
		for (const NativeMatch &nm : native) {
			const IndexedSelector *s = nm.selector;
			if ((s->native_mask & 16) && !(p_parent && p_parent->writing_mode != WRITING_MODE_HORIZONTAL_TB)) {
				continue; // :-godot-vertical: the element the pseudo-element belongs to does not run down the page
			}
			if ((s->native_mask & 32) && !(p_parent && p_parent->writing_mode == WRITING_MODE_VERTICAL_LR)) {
				continue; // :-godot-vertical-lr: or not in vertical-lr
			}
			if ((s->native_mask & 64) && !(p_parent && p_parent->scheme_dark)) {
				continue; // :-godot-dark: or the element is not dark
			}
			if (((s->native_mask & 1) && appearance == 1) || ((s->native_mask & 8) && (appearance == 1 || appearance == 2 || appearance == 3)) || ((s->native_mask & 2) && appearance != 0 && appearance != 3) || ((s->native_mask & 4) && appearance != 2)) {
				continue;
			}
			for (const ExpandedDecl &d : nm.set->decls) {
				consider(r_out, d, nm.set, s->specificity, false, nm.distance);
			}
		}
	}
}

void StyleEngine::Impl::apply_plain_declarations(const Vector<CssDeclaration> &p_decls, const String *p_base, ComputedStyle &r_style, const ComputedStyle *p_parent, const Dom *p_dom, NodeId p_node) {
	StyleContext ctx = make_context(r_style, p_parent, p_dom, p_node);
	ctx.base_path = p_base ? p_base : &base_path;
	DomTreeCounts tree_counts(p_dom, p_node, tree_memo);
	for (const CssDeclaration &d : p_decls) {
		if (String(d.name).begins_with("--")) {
			continue;
		}
		CssProp p = css_property_from_name(d.name);
		if (p == CSS_PROP_INVALID) {
			continue;
		}
		CssTokenList value = d.value;
		if (css_has_var(value)) {
			CssTokenList out;
			CustomLookup lk(r_style.custom_properties.ptr());
			lk.env_vars = &env.env_vars;
			lk.tree = p_dom && p_node != INVALID_NODE ? &tree_counts : nullptr;
			if (!css_substitute_var(value.ptr(), value.size(), lk, out)) {
				continue;
			}
			value = out;
		}
		Vector<LonghandValue> parts;
		if (css_is_shorthand(p)) {
			if (is_css_wide(value.ptr(), value.size())) {
				const CssPropertyInfo &info = css_property_table[p];
				for (int i = 0; i < info.longhand_count; i++) {
					LonghandValue lv;
					lv.prop = (CssProp)css_shorthand_longhands[info.longhand_start + i];
					lv.value = value;
					parts.push_back(lv);
				}
			} else if (!css_expand_shorthand(p, value, ctx, parts)) {
				continue;
			}
		} else {
			LonghandValue lv;
			lv.prop = p;
			lv.value = value;
			parts.push_back(lv);
		}
		for (const LonghandValue &lv : parts) {
			int which = -1;
			if (is_css_wide(lv.value.ptr(), lv.value.size(), &which)) {
				const ComputedStyle *src = (which == 1 || (which >= 2 && css_is_inherited(lv.prop))) && p_parent ? p_parent : &css_initial_style();
				css_copy_property(lv.prop, *src, r_style);
			} else {
				css_apply_longhand(lv.prop, lv.value.ptr(), lv.value.size(), ctx);
			}
		}
	}
}

void StyleEngine::Impl::compute_style(const Dom &p_dom, NodeId p_node, const ComputedStyle *p_parent, int p_parent_kw, PseudoElement p_pseudo, CascadeResult &cr, ComputedStyle &s, int &r_kw) {
	// Whether a length of this style asked the font for a measure (task 736): the style says so, to be worked out again when a face arrives.
	struct FontReadNote {
		ComputedStyle &style;
		bool &seen;
		const uint32_t before = css_font_metric_read_count();
		~FontReadNote() {
			if (css_font_metric_read_count() != before) {
				style.reads_font_metrics = true;
				seen = true;
			}
		}
	} font_read_note{ s, font_readers_seen };
	s = css_initial_style();
	bool is_root = !p_parent && p_pseudo == PSEUDO_ELEMENT_NONE;
	if (p_parent) {
		css_style_inherit_from(*p_parent, s);
		s.scheme_dark = css_resolve_scheme_dark(s.color_scheme, env.prefers_dark); // the user's preference may have changed since the parent was styled
		if (p_parent->appearance != 0 && (p_pseudo != PSEUDO_ELEMENT_NONE || appearance_follows_parent(p_dom, p_node))) {
			s.appearance = p_parent->appearance; // The parts of a control have its appearance.
		}
	}
	if (p_pseudo == PSEUDO_ELEMENT_NONE && p_node != INVALID_NODE) {
		static const StringName lang_name("lang");
		if (const String *lang = p_dom.get_attribute(p_node, lang_name)) {
			s.lang = lang->strip_edges().is_empty() ? StringName() : StringName(lang->strip_edges());
		}
	}
	r_kw = p_parent ? p_parent_kw : 3;
	StyleContext ctx = make_context(s, p_parent, &p_dom, p_node);
	if (has_cq_units) {
		resolve_cq_context(ctx, &p_dom, p_node, p_pseudo != PSEUDO_ELEMENT_NONE);
	}
	if (is_root) {
		s.font_size = 16.0f * env.text_scale; // The initial font-size is medium
		ctx.root_font_size = s.font_size;
	}

	// Custom properties.
	const ElementAnim *custom_anim = nullptr; // Values transitions and animations of custom properties currently give.
	if (p_pseudo == PSEUDO_ELEMENT_NONE) {
		const ElementAnim *ea = anims.getptr(p_node);
		if (ea && !ea->custom_applied.is_empty()) {
			custom_anim = ea;
		}
	}
	bool build_custom = !cr.custom.is_empty() || (!p_parent && !registered.is_empty()) || custom_anim;
	if (!build_custom && p_parent && !registered.is_empty()) {
		const CustomPropertyMap *pm = p_parent->custom_properties.ptr();
		for (const KeyValue<StringName, RegisteredProperty> &kv : registered) {
			if (kv.value.inherits) {
				continue;
			}
			if (!shared_custom_slots || !pm) {
				build_custom = true;
				break;
			}
			// A property that does not inherit starts from its initial value in every element. When the parent's map already holds
			// that for every one of them, the map this element would build is the parent's: it takes the parent's (task 684).
			const CssTokenList *pv = pm->get(kv.key);
			if (kv.value.has_initial ? (!pv || !custom_tokens_equal(*pv, kv.value.initial)) : pv != nullptr) {
				build_custom = true;
				break;
			}
		}
		if (!build_custom) {
			custom_counts.maps_reused++;
		}
	}
	CustomResolver cres;
	cres.env_vars = &env.env_vars;
	if (build_custom) {
		cres.raw = &cr.custom;
		cres.parent = p_parent && p_parent->custom_properties.is_valid() ? p_parent->custom_properties.ptr() : nullptr;
		// Over the parent's map: this element's own entries and nothing copied (a flat copy of it for the control of task 771).
		cres.out = CustomPropertyMap::make_over(cres.parent ? p_parent->custom_properties : Ref<CustomPropertyMap>(), chained_custom_maps);
		cres.registered = &registered;
		cres.ctx = &ctx;
		for (const KeyValue<StringName, RegisteredProperty> &kv : registered) {
			if (!kv.value.inherits) {
				cres.out->erase(kv.key);
			}
			if (kv.value.has_initial && !cres.out->has(kv.key) && (!kv.value.inherits || !p_parent || !cres.parent)) {
				cres.out->set(kv.key, kv.value.initial);
			}
		}
		for (const KeyValue<StringName, Winner> &kv : cr.custom) {
			cres.resolve(kv.key, kv.value);
		}
		if (custom_anim) {
			if (ElementAnim *reads_of = anims.getptr(p_node)) {
				// What this element's own declarations read through var() (task 686, VAL-4): a tick of an animated `--shader-*` that none of
				// them reads is the painter's alone.
				uint16_t reads = 0;
				const auto note = [&](const Winner &p_winner) {
					if (p_winner.decl && p_winner.decl->has_var) {
						reads |= p_winner.decl->var_names != 0 ? p_winner.decl->var_names : uint16_t(CUSTOMS_ANY | 0x7FFF);
					}
				};
				for (uint16_t touched : cr.touched) {
					note(cr.winners[touched]);
				}
				for (const KeyValue<StringName, Winner> &kv : cr.custom) {
					note(kv.value);
				}
				reads_of->custom_var_reads = reads;
				reads_of->custom_var_reads_valid = true;
			}
			// What the animations give replaces the cascaded value; the cascaded one is what the next style change compares with.
			inject_base.clear();
			for (const KeyValue<StringName, CssTokenList> &kv : custom_anim->custom_applied) {
				const CssTokenList *base = cres.out->get(kv.key);
				if (base) {
					inject_base[kv.key] = *base;
				}
				cres.out->set(kv.key, kv.value);
			}
		}
		cres.out->set_canonical();
		if (shared_custom_slots && !custom_anim && cres.parent && cres.font_dependent.is_empty() && CustomPropertyMap::equal(cres.out.ptr(), cres.parent)) {
			// Nothing it declared or reset differs from what it inherits: the parent's map, held once. (Not with a font relative
			// registered value: the font size writes into the element's own map afterwards.)
			s.custom_properties = p_parent->custom_properties;
			custom_counts.maps_reused++;
		} else {
			s.custom_properties = cres.out;
			custom_counts.maps_built++;
		}
	}

	CustomLookup lookup(s.custom_properties.ptr());
	lookup.env_vars = &env.env_vars;
	DomTreeCounts tree_counts(&p_dom, p_node, tree_memo);
	if (p_node != INVALID_NODE) {
		lookup.tree = &tree_counts; // a pseudo-element counts as the element it belongs to
	}
	int count = 0;
	const uint16_t *order = css_property_apply_order(count);
	ctx.rtl = s.direction == DIRECTION_RTL; // inherited; `direction` itself is applied first (css_property_apply_order)
	ctx.wm = s.writing_mode; // likewise inherited, and applied right after `direction`
	Winner rolled_back; // the declaration `revert-layer` rolled the property back to
	// The longhands to look at, in the order of css_property_apply_order(): the ones a rule declared (the cascade lists them) and the four
	// whose step after the value runs whether or not a rule declares them (direction and writing-mode set what the logical properties
	// resolve against, font-size and color settle what depends on them). Every other longhand has nothing to do when nothing declares it.
	uint64_t visit[(CSS_PROP_LONGHAND_COUNT + 63) / 64] = {};
	if (!visit_every_longhand) {
		const uint16_t *ranks = css_property_apply_ranks();
		for (uint16_t t : cr.touched) {
			const uint32_t rank = ranks[t];
			visit[rank >> 6] |= 1ull << (rank & 63);
		}
		for (CssProp always : { CSS_PROP_DIRECTION, CSS_PROP_WRITING_MODE, CSS_PROP_FONT_SIZE, CSS_PROP_COLOR }) {
			const uint32_t rank = ranks[always];
			visit[rank >> 6] |= 1ull << (rank & 63);
		}
	}
	for (int oi = 0; oi < count; oi++) {
		if (!visit_every_longhand) {
			if (!(visit[oi >> 6] & (1ull << (oi & 63)))) {
				continue;
			}
		}
		compute_visits++;
		CssProp p = (CssProp)order[oi];
		const Winner &w = cr.winners[p];
		// A logical property (margin-inline-start ...) applies as the physical one it names for this element's direction, unless
		// a physical declaration (applied before it) is later in the cascade.
		const CssProp pp = css_logical_to_physical(p, ctx.rtl, ctx.wm);
		if (w.decl && pp != p) {
			const Winner &physical = cr.winners[pp];
			if (physical.decl && physical.rank > w.rank) {
				continue;
			}
		}
		if (w.decl) {
			int depth = 0;
			const Winner *cur = &w;
			while (cur) {
				const ExpandedDecl &d = *cur->decl;
				const ComputedStyle *prepared = d.prepared.load();
				if (prepared && prepared_values_enabled && d.prop == p) {
					css_copy_property(p, *prepared, s); // its value was typed when its rule was indexed and is the same for every element
					break;
				}
				ctx.base_path = d.base_path ? d.base_path : &base_path;
				CssTokenList substituted;
				const CssToken *toks = d.value.ptr();
				int n = d.value.size();
				bool failed = false;
				if (d.has_var) {
					if (!css_substitute_var(toks, n, lookup, substituted)) {
						failed = true;
					} else if (d.prop == p) {
						toks = substituted.ptr();
						n = substituted.size();
					} else if (is_css_wide(substituted.ptr(), substituted.size())) {
						toks = substituted.ptr();
						n = substituted.size();
					} else {
						Vector<LonghandValue> parts;
						if (!css_expand_shorthand((CssProp)d.prop, substituted, ctx, parts)) {
							failed = true;
						} else {
							bool found = false;
							for (const LonghandValue &lv : parts) {
								if (lv.prop == p) {
									substituted = lv.value;
									toks = substituted.ptr();
									n = substituted.size();
									found = true;
									break;
								}
							}
							failed = !found;
						}
					}
				}
				const ComputedStyle *unset_src = css_is_inherited(p) && p_parent ? p_parent : &css_initial_style();
				if (failed) {
					css_copy_property(pp, *unset_src, s);
					if (p == CSS_PROP_FONT_SIZE) {
						r_kw = css_is_inherited(p) && p_parent ? p_parent_kw : 3;
					}
					break;
				}
				int which = -1;
				if (is_css_wide(toks, n, &which)) {
					if (which == 4) { // revert-layer: what the cascade gives without this declaration's layer, and the layers above it
						if (depth < 256) {
							rolled_back = *cur;
							revert_cap_prop = (int)p;
							revert_cap_key = layer_key(rolled_back.rank);
							CascadeResult &rollback = rollback_cascade();
							rollback.clear();
							collect_matches(p_dom, p_node, p_pseudo, nullptr, rollback, p_parent, cr.starting);
							revert_cap_prop = -1;
							if (rollback.winners[p].decl) {
								rolled_back = rollback.winners[p];
								cur = &rolled_back;
								depth++;
								continue;
							}
						}
						which = 2; // unset
					} else if (which == 3) { // revert
						const Winner &ua = cr.ua_winners[p];
						if (cur->set->origin != ORIGIN_USER_AGENT && ua.decl && depth == 0) {
							cur = &ua;
							depth++;
							continue;
						}
						which = 2; // unset
					}
					const ComputedStyle *src = which == 0 ? &css_initial_style() : (which == 1 ? (p_parent ? p_parent : &css_initial_style()) : unset_src);
					css_copy_property(pp, *src, s);
					if (p == CSS_PROP_FONT_SIZE) {
						r_kw = (which == 0 || !p_parent) ? 3 : p_parent_kw;
					}
				} else {
					ctx.font_size_keyword = -1;
					if (!css_apply_longhand(p, toks, n, ctx)) {
						css_copy_property(pp, *unset_src, s);
						if (p == CSS_PROP_FONT_SIZE) {
							r_kw = css_is_inherited(p) && p_parent ? p_parent_kw : 3;
						}
					} else if (p == CSS_PROP_FONT_SIZE && ctx.font_size_keyword >= 0) {
						r_kw = ctx.font_size_keyword;
					}
				}
				break;
			}
		}
		if (p == CSS_PROP_DIRECTION) {
			ctx.rtl = s.direction == DIRECTION_RTL;
		}
		if (p == CSS_PROP_WRITING_MODE) {
			ctx.wm = s.writing_mode;
		}
		if (p == CSS_PROP_FONT_SIZE) {
			css_apply_font_size_keyword(s, r_kw, env.text_scale);
			// The text server multiplies a size by 64 in an int: 1e9px (a typo, a hostile page) overflowed it. Browsers clamp too.
			s.font_size = Math::is_finite(s.font_size) ? CLAMP(s.font_size, 0.0f, CSS_MAX_FONT_SIZE) : 16.0f;
			if (is_root) {
				ctx.root_font_size = s.font_size;
				root_font_size = s.font_size;
			}
			if (!cres.font_dependent.is_empty()) {
				cres.recompute_font_dependent(); // em in a registered length means this element's font size.
			}
		} else if (p == CSS_PROP_COLOR) {
			for (int i = 0; i < 4; i++) {
				s.border_color[i] = s.color;
			}
			s.outline_color = s.color;
			s.text_decoration_color = s.color;
		}
	}
	if (env.min_font_size > 0.0f && s.font_size < env.min_font_size) {
		s.font_size = env.min_font_size;
		if (is_root) {
			ctx.root_font_size = root_font_size = s.font_size;
		}
	}
	if (p_pseudo == PSEUDO_ELEMENT_NONE && p_node != INVALID_NODE && (p_dom.get(p_node).state & STATE_TOP_LAYER) && s.position != POSITION_ABSOLUTE && s.position != POSITION_FIXED) {
		s.position = POSITION_ABSOLUTE; // An element in the top layer is positioned (Position 4, Top Layer).
	}
	if (p_pseudo == PSEUDO_ELEMENT_NONE && p_node != INVALID_NODE && unlikely(p_dom.get(p_node).mod_box)) {
		// A confined mod's component (task 829): paint and layout containment clip what is in it, hold its `position: fixed` and keep
		// its z-index inside. An inline box cannot have them, nor can `display: contents` or a part of a table or ruby.
		// (A table takes no paint containment and no max-width, so it is not one either, task 924.)
		if (s.display == DISPLAY_INLINE || s.display == DISPLAY_INLINE_TABLE) {
			s.display = DISPLAY_INLINE_BLOCK;
		} else if (s.display == DISPLAY_CONTENTS || s.display == DISPLAY_TABLE || (s.display >= DISPLAY_TABLE_ROW_GROUP && s.display != DISPLAY_TABLE_CAPTION)) {
			s.display = DISPLAY_BLOCK;
		}
		s.contain |= CONTAIN_LAYOUT | CONTAIN_STYLE | CONTAIN_PAINT;
		hold_mod_box_to_maximum(s);
	} else if (unlikely(p_dom.has_mod_boxes) && p_pseudo == PSEUDO_ELEMENT_NONE && p_node != INVALID_NODE && p_dom.get(p_node).internal && confined_picker_box(p_dom, p_node) != INVALID_NODE && p_dom.get(p_node).tag == SNAME("-godot-pe-picker")) {
		s.contain |= CONTAIN_LAYOUT | CONTAIN_STYLE | CONTAIN_PAINT; // A sandboxed script can still animate() an option.
	}
	if (is_root && s.scheme_dark && !cr.winners[CSS_PROP_COLOR].decl) {
		s.color = Color(1, 1, 1, 1); // the initial `color` is CanvasText, which a dark scheme makes white
	}
	if (cr.styled_control && s.appearance == 0) {
		s.appearance = 3; // see author_styled_control(): reads back as auto, but the parts and the native rules take it as none
	}
	s.outline_author_border = false;
	s.outline_author_radius = false;
	if (s.outline_style != BORDER_NONE) {
		note_outline_shape_authors(cr, s);
	}
	if (tree_counts.used & ~cr.tree_counts) {
		cr.tree_counts |= 4; // its value is this element's own (a var() that brought sibling-index() in, which no declaration of the cascade names)
	}
	css_style_finalize(s, p_parent, is_root);
	css_settle_decorations(s, p_pseudo == PSEUDO_ELEMENT_MARKER);
	if (env.forced_colors) {
		css_apply_forced_colors(s, p_parent, p_dom, p_node, is_root, env.prefers_dark);
	}
}

// ---- StyleEngine ----

namespace {
// One thread's scratch (style_engine_impl.h): made on first use, freed with the thread (and by style_scratch_release() on the main thread, before
// the StringName table is torn down: the styles hold names).
struct ThreadScratch {
	StyleScratch *styles = nullptr;
	LocalVector<CascadeResult *> cascades;
	void release() {
		memdelete(styles);
		styles = nullptr;
		for (CascadeResult *c : cascades) {
			memdelete(c);
		}
		cascades.clear();
	}
	~ThreadScratch() { release(); }
};
ThreadScratch &thread_scratch() {
	static thread_local ThreadScratch scratch;
	return scratch;
}
} // namespace

StyleScratch &style_scratch() {
	ThreadScratch &t = thread_scratch();
	if (!t.styles) {
		t.styles = memnew(StyleScratch);
	}
	return *t.styles;
}

CascadeResult *cascade_scratch_take() {
	ThreadScratch &t = thread_scratch();
	if (t.cascades.is_empty()) {
		return memnew(CascadeResult);
	}
	CascadeResult *c = t.cascades[t.cascades.size() - 1];
	t.cascades.resize(t.cascades.size() - 1);
	return c;
}

void cascade_scratch_give(CascadeResult *p_cascade) {
	if (!p_cascade) {
		return;
	}
	p_cascade->clear();
	thread_scratch().cascades.push_back(p_cascade);
}

void style_scratch_release() {
	thread_scratch().release();
}

StyleEngine::StyleEngine() {
	impl = memnew(Impl);
}

StyleEngine::~StyleEngine() {
	memdelete(impl);
}

const void *StyleEngine::get_user_agent_index_for_test() {
	impl->ensure_index();
	return impl->ua_index;
}

uint32_t StyleEngine::get_own_rule_count_for_test() {
	impl->ensure_index();
	return impl->tix().rules.sets.size() + impl->tix().rules.empty_sets.size();
}

void StyleEngine::set_user_agent_index_shared_for_test(bool p_shared) {
	if (impl->share_ua_index != p_shared) {
		impl->share_ua_index = p_shared;
		impl->index_valid = false;
		impl->style_serial++;
	}
}

void StyleEngine::set_user_agent_sheet_enabled(bool p_enabled) {
	if (impl->ua_enabled != p_enabled) {
		impl->ua_enabled = p_enabled;
		impl->index_valid = false;
		impl->quiet_index_serial = 0;
	}
}

void StyleEngine::set_quirks_mode(bool p_quirks) {
	if (impl->quirks_mode != p_quirks) {
		impl->quirks_mode = p_quirks;
		impl->index_valid = false;
		impl->style_serial++;
	}
}

void StyleEngine::set_sheets(const Vector<StyleSheetEntry> &p_sheets) {
	impl->sheets = p_sheets;
	impl->sheet_revisions_seen = 0;
	for (int i = 0; i < impl->sheets.size(); i++) {
		StyleSheetEntry &e = impl->sheets.write[i];
		e.revision = e.sheet ? e.sheet->revision : 0;
	}
	impl->index_valid = false;
	impl->style_serial++;
}

void StyleEngine::set_sheets_adding_unmatched(const Vector<StyleSheetEntry> &p_sheets) {
	set_sheets(p_sheets);
	impl->quiet_index_serial = impl->style_serial; // any other change to the sheets or the environment before the index is made bumps it, and restyles as ever
}

String StyleEngine::register_property(const String &p_name, const String &p_syntax, bool p_inherits, bool p_has_initial, const String &p_initial_value) {
	Impl &I = *impl;
	const String prefix = "Failed to execute 'registerProperty' on 'CSS': ";
	if (!p_name.begins_with("--") || p_name.length() < 3) {
		return "SyntaxError: " + prefix + "Custom property names must start with '--'.";
	}
	if (I.script_registered.has(StringName(p_name))) {
		return "InvalidModificationError: " + prefix + "The name provided has already been registered.";
	}
	CssTokenList initial;
	css_tokenize(p_initial_value, initial);
	while (!initial.is_empty() && initial[initial.size() - 1].type == CSS_TOKEN_EOF) {
		initial.resize(initial.size() - 1);
	}
	// Whitespace around the value is not part of it.
	int first = 0, last = initial.size();
	while (first < last && initial[first].type == CSS_TOKEN_WHITESPACE) {
		first++;
	}
	while (last > first && initial[last - 1].type == CSS_TOKEN_WHITESPACE) {
		last--;
	}
	CssTokenList trimmed;
	for (int i = first; i < last; i++) {
		trimmed.push_back(initial[i]);
	}
	RegisteredProperty rp;
	switch (I.make_registration(p_syntax.strip_edges(), p_inherits, p_has_initial, trimmed, rp)) {
		case Impl::REG_OK:
			break;
		case Impl::REG_BAD_SYNTAX:
			return "SyntaxError: " + prefix + "The syntax provided is not a valid custom property syntax.";
		case Impl::REG_NO_INITIAL:
			return "SyntaxError: " + prefix + "An initial value must be provided if the syntax is not '*'";
		case Impl::REG_BAD_INITIAL:
			return "SyntaxError: " + prefix + "The initial value provided does not parse for the given syntax.";
		case Impl::REG_NOT_INDEPENDENT:
			return "SyntaxError: " + prefix + "The initial value provided is not computationally independent.";
	}
	I.script_registered[StringName(p_name)] = rp;
	I.registered_epoch++;
	I.keyframes_epoch++; // (keyframes kept across restyles were computed against the registrations that were)
	I.index_valid = false;
	I.style_serial++;
	return String();
}

bool StyleEngine::set_environment(const MediaEnvironment &p_env) {
	const MediaEnvironment &o = impl->env;
	const bool same_but_size = o.device_pixel_ratio == p_env.device_pixel_ratio && o.prefers_dark == p_env.prefers_dark && o.allow_hdr_colors == p_env.allow_hdr_colors && o.prefers_reduced_motion == p_env.prefers_reduced_motion && o.prefers_contrast == p_env.prefers_contrast && o.forced_colors == p_env.forced_colors && o.prefers_reduced_transparency == p_env.prefers_reduced_transparency && o.prefers_reduced_sound == p_env.prefers_reduced_sound && o.text_scale == p_env.text_scale && o.min_font_size == p_env.min_font_size && o.input_gamepad == p_env.input_gamepad && o.hover == p_env.hover && o.pointer_fine == p_env.pointer_fine;
	const bool same = same_but_size && o.viewport_size == p_env.viewport_size && o.same_env_vars(p_env);
	impl->env = p_env;
	if (same) {
		return false;
	}
	if (same_but_size && !impl->viewport_dependent && !impl->media_viewport_dependent && !impl->has_viewport_readers) {
		return false; // Only the size (and what env() reads from the view's place) changed, and nothing that was styled has read either.
	}
	if (same_but_size && impl->resize_selective && !impl->viewport_dependent && impl->index_valid) {
		// Every read of the size is a media query or a style whose slot knows it. A query that says what it said leaves the index as it is.
		bool flipped = false;
		for (const Impl::MediaCheck &check : impl->media_checks) {
			if (css_media_query_matches(check.prelude, p_env) != check.result) {
				flipped = true;
				break;
			}
		}
		if (!flipped) {
			if (impl->has_viewport_readers) {
				impl->style_serial++;
				impl->pending_viewport_restyle = true; // the next update() restyles the elements that read the size, and what inherits from them
			}
			return false;
		}
	}
	impl->style_serial++;
	if (!same_but_size || impl->index_viewport_dependent || impl->media_viewport_dependent) {
		impl->index_valid = false;
	} else {
		impl->force_full = true; // a size that only values were computed from: they are computed again, and the index stays
	}
	return true;
}

void StyleEngine::set_resize_selective(bool p_enabled) {
	impl->resize_selective = p_enabled;
}

void StyleEngine::set_style_sharing_enabled(bool p_enabled) {
	if (impl->sharing_enabled != p_enabled) {
		impl->sharing_enabled = p_enabled;
		impl->force_full = true;
	}
}

bool StyleEngine::is_viewport_height_dependent() const {
	return impl->viewport_height_dependent;
}

void StyleEngine::Impl::forget_shared_styles() {
	for (const KeyValue<uint64_t, SharedStyle> &kv : shared_styles) {
		pending_donor_drops.push_back(kv.value);
	}
	shared_styles.clear();
}

// Whether the table's entry for p_key still names a donor of the pool.
bool StyleEngine::Impl::shared_style_alive(const StylePool &r_pool, uint64_t p_key) const {
	const SharedStyle *hit = shared_styles.getptr(p_key);
	return hit && hit->epoch == r_pool.epoch() && r_pool.is_donor_for(hit->slot, p_key);
}

void StyleEngine::Impl::trim_shared_styles(StylePool &r_pool, uint32_t p_nodes) {
	const uint32_t bound = shared_styles_bound(p_nodes);
	if (shared_styles.size() <= bound) {
		return;
	}
	struct Candidate {
		uint64_t age_key; // the stamp, an entry no element is on first among equals
		uint64_t key;
	};
	LocalVector<Candidate> candidates;
	LocalVector<uint64_t> gone;
	const uint64_t epoch = r_pool.epoch();
	for (const KeyValue<uint64_t, SharedStyle> &kv : shared_styles) {
		if (kv.value.epoch != epoch || !r_pool.is_donor_for(kv.value.slot, kv.key)) {
			gone.push_back(kv.key); // the pool went on without it
			continue;
		}
		candidates.push_back({ (kv.value.stamp << 1) | (r_pool.refs(kv.value.slot) > 0 ? 1 : 0), kv.key });
	}
	for (const uint64_t key : gone) {
		shared_styles.erase(key);
	}
	const uint32_t keep = bound * 3 / 4;
	if (candidates.size() <= keep) {
		return;
	}
	const uint32_t evict = candidates.size() - keep;
	struct OlderFirst {
		bool operator()(const Candidate &a, const Candidate &b) const { return a.age_key < b.age_key; }
	};
	SortArray<Candidate, OlderFirst> sorter;
	sorter.nth_element(0, candidates.size(), evict, candidates.ptr());
	for (uint32_t i = 0; i < evict; i++) {
		const SharedStyle *hit = shared_styles.getptr(candidates[i].key);
		r_pool.drop_donor(hit->slot);
		shared_styles.erase(candidates[i].key);
	}
	sharing_stats.evicted += evict;
}

void StyleEngine::Impl::trim_element_shares(const StylePool &r_pool, uint32_t p_nodes) {
	const uint32_t bound = element_shares_bound(p_nodes);
	if (element_shares.size() <= bound) {
		return;
	}
	struct Candidate {
		uint64_t stamp;
		uint64_t key;
	};
	LocalVector<Candidate> candidates;
	LocalVector<uint64_t> gone;
	for (const KeyValue<uint64_t, ElementShare> &kv : element_shares) {
		if (!shared_style_alive(r_pool, kv.value.share_key)) {
			gone.push_back(kv.key); // its donor was let go of: the entry could not be used
			continue;
		}
		candidates.push_back({ kv.value.stamp, kv.key });
	}
	for (const uint64_t key : gone) {
		element_shares.erase(key);
	}
	sharing_stats.evicted += gone.size();
	const uint32_t keep = bound * 3 / 4;
	if (candidates.size() <= keep) {
		return;
	}
	const uint32_t evict = candidates.size() - keep;
	struct OlderFirst {
		bool operator()(const Candidate &a, const Candidate &b) const { return a.stamp < b.stamp; }
	};
	SortArray<Candidate, OlderFirst> sorter;
	sorter.nth_element(0, candidates.size(), evict, candidates.ptr());
	for (uint32_t i = 0; i < evict; i++) {
		element_shares.erase(candidates[i].key);
	}
	sharing_stats.evicted += evict;
}

StyleEngine::StyleCounts StyleEngine::count_styles(const Dom &p_dom, const StyleResult &p_result) const {
	StyleCounts c;
	c.result_slots = p_result.styles.live_count() - p_result.styles.orphan_count();
	c.table_copies = p_result.styles.orphan_count();
	for (const KeyValue<NodeId, ElementAnim> &kv : impl->anims) {
		c.animation_bases += kv.value.has_base ? 1 : 0;
	}
	HashSet<int32_t> unique;
	for (uint32_t i = 0; i < p_dom.size(); i++) {
		if (p_dom.is_alive(i) && p_dom.get(i).style_index >= 0) {
			c.styled_nodes++;
			unique.insert(p_dom.get(i).style_index);
		}
	}
	c.unique_styles = unique.size();
	return c;
}

void StyleEngine::set_style_pooling_enabled(bool p_enabled) {
	impl->pooling_enabled = p_enabled;
}

bool StyleEngine::is_style_pooling_enabled() const {
	return impl->pooling_enabled;
}

bool StyleEngine::is_style_sharing_enabled() const {
	return impl->sharing_enabled;
}

StyleEngine::SharingStats StyleEngine::get_sharing_stats() const {
	return impl->sharing_stats;
}

int32_t StyleEngine::get_fingerprint_leaf_count() const {
	return impl->tix().fp_leaves.size();
}

bool StyleEngine::is_fingerprint_sharing_on() const {
	return impl->fp_ok;
}

int32_t StyleEngine::get_share_table_size() const {
	return impl->shared_styles.size();
}

int32_t StyleEngine::get_element_share_table_size() const {
	return impl->element_shares.size();
}

void StyleEngine::reset_sharing_stats() {
	impl->sharing_stats = SharingStats();
}

const MediaEnvironment &StyleEngine::get_environment() const {
	return impl->env;
}

void StyleEngine::set_document_base_path(const String &p_path) {
	if (impl->base_path != p_path) {
		impl->base_path = p_path;
		impl->index_valid = false;
		impl->quiet_index_serial = 0;
	}
}

bool StyleEngine::has_pending_events() const {
	return !impl->events.is_empty() || !impl->anim_events.is_empty();
}

Vector<StyleEvent> StyleEngine::take_events() {
	Vector<StyleEvent> e = impl->events;
	impl->events.clear();
	return e;
}

const CssRule *StyleEngine::find_keyframes(const StringName &p_name) const {
	impl->ensure_index();
	const CssRule *const *r = impl->keyframes.getptr(p_name);
	return r ? *r : nullptr;
}

Vector<const CssRule *> StyleEngine::get_font_face_rules() const {
	impl->ensure_index();
	return impl->font_faces;
}

const Vector<String> &StyleEngine::get_view_transition_types() const {
	impl->ensure_index();
	return impl->view_transition_types;
}

bool StyleEngine::get_view_transition_navigation() const {
	impl->ensure_index();
	return impl->view_transition_navigation;
}

bool StyleEngine::has_container_queries() const {
	impl->ensure_index();
	return impl->has_container_rules || impl->has_cq_units;
}

Vector<NodeId> StyleEngine::get_query_containers() const {
	Vector<NodeId> out;
	for (const KeyValue<NodeId, ContainerInfo> &kv : impl->containers) {
		out.push_back(kv.key);
	}
	return out;
}

uint64_t StyleEngine::get_has_invalidation_steps() const {
	return g_has_invalidation_steps;
}

uint32_t StyleEngine::get_unkeyed_state_reads() const {
	uint32_t bits = 0;
	for (const Impl::ReadKey &k : impl->tix().reads.states) {
		if (k.type == SEL_UNIVERSAL) {
			bits |= k.bits;
		}
	}
	if (impl->ua_index) {
		for (const Impl::ReadKey &k : impl->ua_index->reads.states) {
			if (k.type == SEL_UNIVERSAL) {
				bits |= k.bits;
			}
		}
	}
	return bits;
}

uint64_t StyleEngine::get_style_walk_children() const {
	return impl->walk_children;
}

uint32_t StyleEngine::get_whole_style_updates_for_test() const {
	return impl->whole_style_updates;
}

StyleEngine::CustomCounts StyleEngine::get_custom_counts() const {
	return impl->custom_counts;
}

StyleEngine::CustomMapStats StyleEngine::get_custom_map_stats(const Dom &p_dom, const StyleResult &p_result) const {
	CustomMapStats stats;
	HashSet<const CustomPropertyMap *> seen;
	HashSet<int32_t> slots;
	for (uint32_t i = 0; i < p_dom.size(); i++) {
		if (!p_dom.is_alive(i) || p_dom.get(i).style_index < 0 || slots.has(p_dom.get(i).style_index)) {
			continue;
		}
		slots.insert(p_dom.get(i).style_index);
		const CustomPropertyMap *top = p_result.styles[p_dom.get(i).style_index].custom_properties.ptr();
		if (top) {
			stats.resolved += top->size();
			stats.longest_chain = MAX(stats.longest_chain, int(top->depth) + 1);
		}
		for (const CustomPropertyMap *m = top; m && !seen.has(m); m = m->parent.ptr()) {
			seen.insert(m);
			stats.maps++;
			stats.entries += m->own_entries();
		}
	}
	return stats;
}

void StyleEngine::set_chained_custom_maps_for_test(bool p_on) {
	impl->chained_custom_maps = p_on;
}

uint64_t StyleEngine::get_custom_subtrees_skipped() const {
	return impl->custom_subtrees_skipped;
}

uint64_t StyleEngine::get_custom_stale_fixed() const {
	return impl->custom_stale_fixed;
}

void StyleEngine::set_skip_custom_subtrees_for_test(bool p_on) {
	impl->skip_custom_subtrees = p_on;
}

void StyleEngine::set_shared_custom_slots_for_test(bool p_on) {
	impl->shared_custom_slots = p_on;
}

uint64_t StyleEngine::get_restyled_element_count() const {
	return impl->restyled_elements;
}

StyleEngine::MatchStats StyleEngine::get_match_stats() const {
	return impl->match_scratch.is_made() ? impl->match_scratch->stats : MatchStats();
}

void StyleEngine::set_brute_force_matching_for_test(bool p_on) {
	impl->brute_force_matching = p_on;
}

void StyleEngine::set_prepare_min_elements_for_test(uint32_t p_count) {
	impl->prepare_min_elements = p_count;
	impl->force_full = true;
	impl->style_serial++;
}

void StyleEngine::set_prepared_values_for_test(bool p_on) {
	impl->prepared_values_enabled = p_on;
	impl->force_full = true;
	impl->style_serial++;
}

uint32_t StyleEngine::get_ua_prepared_bank_count_for_test(bool p_quirks) {
	return Impl::shared_ua_index(p_quirks)->rules.prepared.bank_count();
}

uint32_t StyleEngine::get_prepared_bank_count_for_test() const {
	impl->ensure_index();
	return impl->tix().rules.prepared.bank_count();
}

uint64_t StyleEngine::get_compute_visits() const {
	return impl->compute_visits;
}

void StyleEngine::set_visit_every_longhand_for_test(bool p_on) {
	impl->visit_every_longhand = p_on;
}

uint64_t StyleEngine::get_patched_element_count() const {
	return impl->patched_elements;
}

bool StyleEngine::get_container_size(NodeId p_node, Vector2 &r_size) const {
	const ContainerInfo *ci = impl->containers.getptr(p_node);
	if (!ci || !ci->has_size) {
		return false;
	}
	r_size = Vector2(ci->width, ci->height);
	return true;
}

bool StyleEngine::set_container_size(Dom &p_dom, NodeId p_node, const Vector2 &p_content_size) {
	Impl &I = *impl;
	ContainerInfo *ci = I.containers.getptr(p_node);
	if (!ci) {
		return false;
	}
	if (!p_dom.is_alive(p_node)) {
		I.containers.erase(p_node);
		return false;
	}
	const bool had = ci->has_size;
	const float old_w = ci->width, old_h = ci->height;
	if (had && old_w == p_content_size.x && old_h == p_content_size.y) {
		return false;
	}
	ci->has_size = true;
	ci->width = p_content_size.x;
	ci->height = p_content_size.y;
	if (!I.has_container_rules && !I.has_cq_units) {
		return false;
	}
	if (!I.has_cq_units) {
		// Only conditions read the size: restyle when one of them answers differently now. Before the first size, nothing
		// matched, so only a condition that is true now matters.
		bool flips = false;
		for (const ContainerCondition &cond : I.container_conditions) {
			if ((cond.axes & (CONTAINER_AXIS_INLINE | CONTAINER_AXIS_BLOCK)) == 0 || (cond.axes & ci->axes) != cond.axes || (cond.name != StringName() && !ci->names.has(cond.name))) {
				continue;
			}
			const bool now = I.container_condition_matches(cond, *ci, p_content_size.x, p_content_size.y);
			const bool before = had && I.container_condition_matches(cond, *ci, old_w, old_h);
			if (now != before) {
				flips = true;
				break;
			}
		}
		if (!flips) {
			return false;
		}
	}
	return I.mark_container_restyle(p_dom, p_node, !had);
}

// Descendants (and the container's own pseudo-elements, which query it) restyle: the container itself does not read its own size.
bool StyleEngine::Impl::mark_container_restyle(Dom &p_dom, NodeId p_node, bool p_first) {
	bool marked = false;
	for (NodeId c = p_dom.get(p_node).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		if (p_dom.get(c).type != NODE_ELEMENT) {
			continue;
		}
		p_dom.mark_dirty(c, DIRTY_STYLE);
		p_dom.add_dirty_bits(c, DIRTY_SUBTREE_STYLE);
		marked = true;
	}
	if (has_container_pseudo_rules) {
		p_dom.mark_dirty(p_node, DIRTY_STYLE);
		marked = true;
	}
	if (marked && p_first) {
		initial_container_restyle = true;
	}
	return marked;
}

bool StyleEngine::is_anchored_container(NodeId p_node) const {
	const ContainerInfo *ci = impl->containers.getptr(p_node);
	return ci && (ci->axes & CONTAINER_AXIS_ANCHORED);
}

bool StyleEngine::set_anchored_state(Dom &p_dom, NodeId p_node, const AnchoredState &p_state) {
	Impl &I = *impl;
	ContainerInfo *ci = I.containers.getptr(p_node);
	if (!ci || !(ci->axes & CONTAINER_AXIS_ANCHORED)) {
		return false;
	}
	if (!p_dom.is_alive(p_node)) {
		I.containers.erase(p_node);
		return false;
	}
	ContainerInfo before = *ci;
	ci->has_anchor_state = p_state.placed;
	ci->fallback_used = p_state.placed && p_state.fallback_used;
	ci->fallback = ci->fallback_used ? p_state.fallback : PositionTryOption();
	ci->side = p_state.placed ? p_state.side : (uint8_t)ANCHOR_SIDE_NONE;
	ci->corner = p_state.placed ? p_state.corner : (uint8_t)ANCHOR_CORNER_NONE;
	ci->writing = p_state.placed ? p_state.writing : 0;
	if (before.has_anchor_state == ci->has_anchor_state && before.fallback_used == ci->fallback_used && before.side == ci->side && before.corner == ci->corner && before.writing == ci->writing && (!ci->fallback_used || before.fallback == ci->fallback)) {
		return false;
	}
	if (!I.has_container_rules) {
		return false;
	}
	// Restyle only when some anchored() condition for this container answers differently now.
	bool flips = false;
	for (const ContainerCondition &cond : I.container_conditions) {
		if (!(cond.axes & CONTAINER_AXIS_ANCHORED) || (cond.axes & ci->axes) != cond.axes || (cond.name != StringName() && !ci->names.has(cond.name))) {
			continue;
		}
		const bool now = ci->has_anchor_state && I.container_condition_matches(cond, *ci, ci->width, ci->height);
		const bool was = before.has_anchor_state && I.container_condition_matches(cond, before, before.width, before.height);
		if (now != was) {
			flips = true;
			break;
		}
	}
	if (!flips) {
		return false;
	}
	return I.mark_container_restyle(p_dom, p_node, !before.has_anchor_state);
}

// The properties that apply to ::first-line (and, with p_letter, ::first-letter): fonts, colour, backgrounds, text decoration and
// shadow, spacing, line height, text transform and vertical alignment; the box properties (margin, padding, border, float and
// initial-letter) only for ::first-letter.
static bool first_part_allows(CssProp p_prop, bool p_letter) {
	struct Tables {
		bool line[CSS_PROP_LONGHAND_COUNT];
		bool letter[CSS_PROP_LONGHAND_COUNT];
	};
	static const Tables tables = [] {
		Tables t;
		for (int i = 0; i < CSS_PROP_LONGHAND_COUNT; i++) {
			const String n = css_property_table[i].name;
			const bool common = n == "color" || n.begins_with("font") || n == "letter-spacing" || n == "word-spacing" || n == "line-height" || n == "text-transform" || n.begins_with("text-decoration") || n.begins_with("text-underline") || n == "text-shadow" || n == "vertical-align" || n.begins_with("background") || n.begins_with("-webkit-text-stroke") || n.begins_with("-webkit-text-fill");
			t.line[i] = common;
			t.letter[i] = common || n.begins_with("margin") || n.begins_with("padding") || (n.begins_with("border") && n != "border-collapse" && n != "border-spacing") || n == "float" || n.begins_with("initial-letter") || n == "box-shadow";
		}
		return t;
	}();
	return p_prop < CSS_PROP_LONGHAND_COUNT && (p_letter ? tables.letter[p_prop] : tables.line[p_prop]);
}

static void first_part_filter(CascadeResult &r_cascade, bool p_letter) {
	LocalVector<uint16_t> kept;
	for (uint16_t p : r_cascade.touched) {
		if (first_part_allows((CssProp)p, p_letter)) {
			kept.push_back(p);
		} else {
			r_cascade.winners[p] = Winner();
			r_cascade.ua_winners[p] = Winner();
		}
	}
	r_cascade.touched = kept;
	r_cascade.custom.clear();
}

void StyleEngine::set_max_animations(int32_t p_max) {
	impl->max_animations = MAX(0, p_max);
	impl->warned_animations = false;
}

bool StyleEngine::Impl::clear_pseudo_styles(StyleResult &r_result, NodeId p_node) {
	bool cleared = false;
	for (int pe = PSEUDO_ELEMENT_BEFORE; pe <= PSEUDO_ELEMENT_BACKDROP; pe++) {
		const uint64_t key = (uint64_t(p_node) << 8) | uint64_t(pe);
		if (const int32_t *existing = r_result.pseudo_index.getptr(key)) {
			if (r_result.pseudo_styles[*existing].style_index >= 0) {
				r_result.styles.release(r_result.pseudo_styles[*existing].style_index);
				r_result.pseudo_styles.write[*existing].style_index = -1;
				cleared = true;
			}
		}
	}
	return cleared;
}

void StyleEngine::Impl::clear_hidden_subtree(Dom &p_dom, StyleResult &r_result, NodeId p_root, bool p_only_styled_or_dirty, LocalVector<NodeId> *r_deferred_anim_erase) {
	static constexpr uint8_t STYLE_BITS = DIRTY_STYLE | DIRTY_CHILD_STYLE | DIRTY_SUBTREE_STYLE | DIRTY_CHILDREN_CHANGED;
	LocalVector<NodeId> work;
	for (NodeId c = p_dom.get(p_root).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		work.push_back(c);
	}
	while (!work.is_empty()) {
		const NodeId n = work[work.size() - 1];
		work.resize(work.size() - 1);
		if (!p_dom.is_alive(n)) {
			continue;
		}
		Node &nn = p_dom.get_mut(n);
		if (nn.type != NODE_ELEMENT) {
			nn.dirty &= ~STYLE_BITS;
			nn.style_structural = false;
			continue;
		}
		const bool had_style = nn.style_index >= 0;
		const bool had_dirty = (nn.dirty & STYLE_BITS) != 0;
		ElementAnim *ea = anims.getptr(n);
		const bool had_container = containers.has(n);
		if (p_only_styled_or_dirty && !had_style && !had_dirty && !ea && !had_container) {
			continue;
		}
		r_result.drop_style(p_dom, n);
		nn.dirty &= ~STYLE_BITS;
		nn.style_structural = false;
		if (!r_result.pseudo_index.is_empty()) {
			clear_pseudo_styles(r_result, n);
		}
		if (had_container) {
			containers.erase(n);
		}
		if (!styled_once.is_empty()) {
			styled_once.erase((uint64_t(nn.generation) << 32) | uint64_t(n));
		}
		if (ea) {
			if (!ea->scripts.is_empty()) {
				ea->has_base = false;
				for (ScriptAnimation &sa : ea->scripts) {
					sa.keyframes_dirty = true;
				}
			}
			cancel_css_animations(n, *ea, true, r_deferred_anim_erase);
		}
		for (NodeId c = nn.first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
			work.push_back(c);
		}
	}
}

// The elements reset_motion() marked lose their style now, inside the update that restyles them: what clear_hidden_subtree() does for a
// subtree that goes display: none, for the elements themselves (their style, their pseudo-element styles, their first-style memory).
void StyleEngine::Impl::drop_first_style_pending(Dom &p_dom, StyleResult &r_result) {
	for (const NodeId n : first_style_pending) {
		if (!p_dom.is_alive(n) || p_dom.get(n).type != NODE_ELEMENT) {
			continue;
		}
		Node &nn = p_dom.get_mut(n);
		r_result.drop_style(p_dom, n);
		if (!r_result.pseudo_index.is_empty()) {
			clear_pseudo_styles(r_result, n);
		}
		containers.erase(n);
		styled_once.erase((uint64_t(nn.generation) << 32) | uint64_t(n));
	}
	first_style_pending.clear();
}

uint32_t StyleEngine::reset_motion(Dom &p_dom, StyleResult &r_result, double p_time) {
	Impl &I = *impl;
	I.forget_destroyed(p_dom);
	I.now = p_time;
	I.events.clear();
	I.anim_events.clear();
	LocalVector<NodeId> cancelled;
	for (KeyValue<NodeId, ElementAnim> &kv : I.anims) {
		cancelled.push_back(kv.key);
	}
	for (const NodeId n : cancelled) {
		if (ElementAnim *ea = I.anims.getptr(n)) {
			I.cancel_css_animations(n, *ea, true, nullptr);
		}
	}
	I.anim_events.clear(); // (the cancel events say nothing to a page that is starting again)
	I.styled_once.clear();
	I.first_style_pending.clear();
	uint32_t marked = 0;
	for (uint32_t i = 0; i < p_dom.size(); i++) {
		if (!p_dom.is_alive(i) || p_dom.get(i).type != NODE_ELEMENT) {
			continue;
		}
		const int32_t slot = p_dom.get(i).style_index;
		bool moves = I.has_starting_rules || cancelled.has(i);
		if (!moves && r_result.styles.has_slot(slot)) {
			const ComputedStyle &style = r_result.styles[slot];
			moves = !style.transitions.is_empty() || !style.animations.is_empty();
		}
		if (moves) {
			I.first_style_pending.push_back(i);
			p_dom.mark_dirty(i, DIRTY_STYLE | DIRTY_SUBTREE_STYLE);
			marked++;
		}
	}
	return marked;
}

bool StyleEngine::has_script_animations() const {
	for (const KeyValue<NodeId, ElementAnim> &kv : impl->anims) {
		if (!kv.value.scripts.is_empty()) {
			return true;
		}
	}
	return false;
}

bool StyleEngine::has_motion() const {
	for (const KeyValue<NodeId, ElementAnim> &kv : impl->anims) {
		if (!kv.value.transitions.is_empty() || !kv.value.animations.is_empty() || !kv.value.scripts.is_empty()) {
			return true;
		}
	}
	return !impl->events.is_empty() || !impl->anim_events.is_empty();
}

// Marks for restyle the elements whose style (or a pseudo-element's) was computed from the viewport's size.
void StyleEngine::Impl::mark_viewport_readers(Dom &p_dom, StyleResult &r_result) {
	for (uint32_t i = 0; i < p_dom.size(); i++) {
		if (!p_dom.is_alive(i)) {
			continue;
		}
		const Node &n = p_dom.get(i);
		if (n.type != NODE_ELEMENT || n.style_index < 0 || !r_result.styles.has_slot(n.style_index)) {
			continue;
		}
		if (r_result.styles.entry(n.style_index).reads_viewport) {
			p_dom.mark_dirty(i, DIRTY_STYLE);
			viewport_restyled_marks++;
		}
	}
	for (const StyleResult::PseudoStyle &ps : r_result.pseudo_styles) {
		if (ps.style_index >= 0 && r_result.styles.has_slot(ps.style_index) && r_result.styles.entry(ps.style_index).reads_viewport && p_dom.is_alive(ps.element)) {
			p_dom.mark_dirty(ps.element, DIRTY_STYLE);
			viewport_restyled_marks++;
		}
	}
}

namespace {
// The styles an update works elements out into: made when the first element needs one and kept for the rest of the update, not made for each
// element (a whole style is written before it is read, so nothing of the one before is seen). Freed with the update.
struct RestyleScratch {
	ComputedStyle *computed = nullptr;
	ComputedStyle *starting_style = nullptr;
	ComputedStyle &result() {
		if (!computed) {
			computed = memnew(ComputedStyle);
		}
		return *computed;
	}
	ComputedStyle &starting() {
		if (!starting_style) {
			starting_style = memnew(ComputedStyle);
		}
		return *starting_style;
	}
	~RestyleScratch() {
		if (computed) {
			memdelete(computed);
		}
		if (starting_style) {
			memdelete(starting_style);
		}
	}
};
} // namespace

// Task 684: an element that reads no custom property takes the map it inherits. The first element on a shared old style makes the copy of the
// style with that map, the others move to it: U distinct styles stay U, not one per element. Per old slot: the map, the style made for it and
// that style's class (a slot that has been let go of and made again has another).
int32_t StyleEngine::Impl::inherit_customs(Dom &p_dom, StyleResult &r_result, NodeId p_node, int32_t p_slot, const Ref<CustomPropertyMap> &p_map) {
	if (shared_custom_slots) {
		if (LocalVector<CustomsMove> *moves = customs_moves.getptr(p_slot)) {
			for (const CustomsMove &m : *moves) {
				if (m.map == p_map && r_result.styles.has_slot(m.to) && !r_result.styles.entry(m.to).parked && r_result.styles.entry(m.to).klass == m.klass) {
					r_result.styles.retain(m.to);
					r_result.move_to_slot(p_dom, p_node, m.to);
					custom_counts.slot_moves++;
					return m.to;
				}
			}
		}
	}
	const bool shared = r_result.styles.refs(p_slot) > 1 || r_result.styles.is_donor(p_slot);
	r_result.writable(p_dom, p_node)->custom_properties = p_map;
	const int32_t slot = p_dom.get(p_node).style_index; // a shared style was copied first
	r_result.styles.klass(slot) = next_style_class++;
	if (shared) {
		custom_counts.slot_copies++;
		if (shared_custom_slots) {
			customs_moves[p_slot].push_back({ p_map, slot, r_result.styles.entry(slot).klass });
		}
	}
	return slot;
}

// Task 771: gives every element left on a map it should not have (below a subtree an update skipped) the map of its parent. Readers of the
// custom properties of a style by node (get_computed_value_text() and compute_on_demand()) need not call it; tests that compare the styles
// slot by slot do.
void StyleEngine::settle_custom_maps(Dom &p_dom, StyleResult &r_result) {
	Impl &I = *impl;
	if (I.custom_subtrees_skipped == 0 || !I.customs_subtree_valid || !I.registered.is_empty()) {
		return;
	}
	I.customs_moves.clear();
	LocalVector<NodeId> order;
	for (NodeId n = p_dom.get_document(); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, INVALID_NODE)) {
		order.push_back(n);
	}
	for (const NodeId n : order) {
		const Node &node = p_dom.get(n);
		if (node.type != NODE_ELEMENT || node.parent == INVALID_NODE || node.parent == p_dom.get_document() || node.style_index < 0 || p_dom.get(node.parent).style_index < 0) {
			continue;
		}
		const int32_t slot = node.style_index;
		const int32_t parent_slot = p_dom.get(node.parent).style_index;
		if (!r_result.styles.has_slot(slot) || !r_result.styles.has_slot(parent_slot) || (r_result.styles.entry(slot).uses_customs & CUSTOMS_ANY) || element_animates_customs(I.anims.getptr(n))) {
			continue;
		}
		const Ref<CustomPropertyMap> inherited = r_result.styles[parent_slot].custom_properties;
		if (r_result.styles[slot].custom_properties != inherited) {
			I.inherit_customs(p_dom, r_result, n, slot, inherited);
			I.custom_stale_fixed++;
		}
	}
	I.customs_moves.clear();
}

namespace {

// One run of StyleEngine::update(), in steps. Each step is a method that reads and writes the members below: what the walk knows of the
// element it is at (the parent_* values, its dirty bits, the style it had) and of the style being made for it. update() calls the steps of
// the start in order, walk() goes through the elements that have to be looked at with an explicit stack (a recursion would not fit a deep
// page), and visit() takes the way an element's style is made: the custom properties it inherits changed (restyle_customs_only), a script
// wrote only inline values (patch_inline_style), or the whole of it is made again (restyle_element), by taking the style of another
// element or a donor of the same cascade when that is the same style, and by working it out when it is not.
struct StyleUpdate {
	using Impl = StyleEngine::Impl;
	Impl &I;
	Dom &dom;
	StyleResult &result;
	RestyleScratch &scratch;
	// The style an element is worked out into, written whole before it is read (compute_style() or take_donor()'s copy). Made when the first
	// element needs one: an update that only patches inline values never makes it (a whole style is costly to make and free, task 815).
	ComputedStyle &ns() { return scratch.result(); }

	bool full = false;
	bool any_change = false;
	bool force_below = false;
	// Task 771: what an element and the ones below it read of the custom properties, kept for every element (I.customs_subtree): what a changed
	// property can reach is decided from it without visiting them. note_customs_reads() adds what an element reads to it and to every
	// element above it (stopping where they have it already: they hold what is below them).
	bool track_customs = false;
	bool can_skip_customs = false;
	NodeId doc = INVALID_NODE;
	static constexpr uint8_t STYLE_BITS = DIRTY_STYLE | DIRTY_CHILD_STYLE | DIRTY_SUBTREE_STYLE | DIRTY_CHILDREN_CHANGED;

	struct Frame {
		NodeId parent_node = INVALID_NODE;
		NodeId next = INVALID_NODE;
		int32_t slot;
		bool force;
		bool bloom;
		bool subtree; // Every descendant recomputes (DIRTY_SUBTREE_STYLE above).
		bool customs_only; // The children recompute only because the custom properties they inherit changed.
		uint32_t fp; // Style sharing fingerprint of parent_node, once `fp_known`: made when a child asks (a walk down to one changed element asks for none).
		bool fp_known;
		bool pos_changed = false; // The children are forced because the position of parent_node (or of an ancestor of it) among its siblings may have changed.
		bool siblings_changed = false; // The child list of parent_node changed and a selector counts from its end: the place of every child may be another (the Dom marks only the siblings that read it from the start).
		uint16_t customs_bloom = 0; // With customs_only: the custom properties (custom_map_changes()) whose value is not what the children's styles were made with.
	};
	LocalVector<Frame> stack;

	// What the walk knows of the element it is at.
	NodeId child = INVALID_NODE;
	bool parent_force = false;
	int32_t parent_slot = -1;
	NodeId parent_node = INVALID_NODE;
	bool parent_subtree = false;
	bool parent_pos_changed = false;
	bool parent_siblings_changed = false;
	bool parent_customs_only = false;
	uint16_t parent_customs_bloom = 0;
	uint32_t parent_frame = 0;
	bool fp_enabled = false;
	uint32_t child_fp = 0;
	bool have_fp = false;
	uint8_t dirty_bits = 0;
	bool child_dirty = false;
	bool need = false;
	bool changed = false;
	bool inherits_changed = true; // Do the children have to recompute because of what this element's style became?
	bool root_overflow_flip = false; // The root's overflow turned visible or stopped being: its children restyle (the body's depends on it).
	bool container_restyle = false; // The element became, stopped being or changed as a query container: its subtree restyles.
	int32_t slot = -1;
	bool was_styled = false;
	Display old_display = DISPLAY_INLINE;
	bool old_hit_special = false; // (hit testing prunes by it: moves I.hit_stamp)
	bool customs_only = false; // This element's children recompute only because of custom properties.
	uint16_t customs_bloom = 0; // ... and the custom properties that moved.
	uint8_t patch_diff = 0; // what the inline values written straight into the style changed
	bool skip_subtree = false; // task 771: nothing below this element reads what changed, so the walk does not go below it

	// What restyle_element() works out for it.
	const ComputedStyle *parent_style = nullptr;
	int parent_kw = 3;
	float old_root_fs = 0;
	int kw = 3;
	uint64_t share_key = 0;
	bool shareable = false;
	uint64_t inline_hash = 0;
	uint32_t style_class = 0;
	uint16_t uses_customs = 0; // the custom properties it reads (cascade_uses_customs())
	bool reads_vp = false; // computing the style read the size of the viewport (the slot says so)
	// A style the element can take whole, from a donor of the pool, when nothing below would change it: no animation entry
	// (transitions, animations, script animations, animated custom properties), none declared, not the body (its overflow goes
	// to the viewport). @starting-style only matters to an element that animates, which this is not.
	int32_t adopt_slot = -1;
	bool adopt_possible_for_new = false; // a style computed here would be adoptable: it is registered as the donor itself
	bool fp_active = false;
	uint64_t element_key = 0;
	bool took_share = false;
	uint32_t sibling_steps_before = 0;
	bool had_old = false;
	uint8_t diff = 0;

	StyleUpdate(Impl &p_impl, Dom &p_dom, StyleResult &r_result, RestyleScratch &r_scratch) :
			I(p_impl), dom(p_dom), result(r_result), scratch(r_scratch) {}

	static const StringName &body_tag() {
		static const StringName tag("body");
		return tag;
	}

	// ---- Before the walk ----

	void forget_dead() {
		I.forget_destroyed(dom);
		if (!I.first_style_pending.is_empty()) {
			I.drop_first_style_pending(dom, result);
		}
	}

	void prepare_index() {
		I.prepare_hint = dom.size();
		I.ensure_index();
		if (I.prepared_values_enabled && !I.shared_index && I.ix.rules.finalized && !I.ix.rules.values_prepared && I.prepare_hint >= I.prepare_min_elements) {
			Impl::prepare_rule_values(I.ix.rules, I.quirks_mode); // (the page grew past what a view this small pays for, or the index was built while it was small)
		}
		if (I.prepared_values_enabled && I.ua_index && I.prepare_hint >= I.prepare_min_elements) {
			// The user agent sheet's values too: typing them costs more than a small page saves by it (on the web it compiles every property
			// parser the sheet names, in the frame of the first update).
			Impl::prepare_ua_values(I.quirks_mode);
		}
	}

	void attach_result(StyleEngine *p_engine) {
		I.picker_parent_select = INVALID_NODE; // the picker style options inherit is made again each update
		result.engine = p_engine;
		result.position_try_rules = &I.position_try;
		result.counter_styles = &I.counter_styles;
		dom.set_track_tree_changes(I.has_has_selectors); // :has() reads child list changes from the ancestors
		I.apply_sibling_reads(dom);
	}

	// Whether this is a full restyle, and what the log of invalidations says is to be styled again.
	void decide_full(bool p_full) {
		I.suppress_transitions = I.initial_container_restyle;
		I.initial_container_restyle = false;
		full = p_full || I.force_full;
		I.force_full = false;
		if (dom.style_invalidations_overflowed()) {
			full = true; // Changes were dropped from the log: cannot tell what they touched.
		}
		if (full) {
			dom.clear_style_invalidations();
		} else {
			I.apply_invalidations(dom);
		}
		dom.note_dirty_cleared(); // the bits below are cleared as the walk goes: what climbs recorded before no longer holds
	}

	void release_dead_styles() {
		{
			// The elements destroyed since the last update let go of their slots (a full restyle starts the table again).
			LocalVector<int32_t> released;
			dom.take_released_styles(released);
			if (!full) {
				for (const int32_t released_slot : released) {
					if (result.styles.has_slot(released_slot)) {
						result.styles.release(released_slot);
					}
				}
			}
		}
		if (!full && result.styles.used_count() > 2 * (int)dom.size() + 64) {
			full = true; // Compact: the slots of pseudo-elements that went are not reused.
		}
	}

	// The sharing table's donors: the table lets go of them all at once when it grows large (the elements on a donor keep it).
	void drop_shared_table() {
		for (const KeyValue<uint64_t, StyleEngine::Impl::SharedStyle> &kv : I.shared_styles) {
			if (kv.value.epoch == result.styles.epoch()) {
				result.styles.drop_donor(kv.value.slot);
			}
		}
		I.shared_styles.clear();
	}

	void drop_pending_donors() {
		for (const StyleEngine::Impl::SharedStyle &d : I.pending_donor_drops) {
			if (d.epoch == result.styles.epoch()) {
				result.styles.drop_donor(d.slot);
			}
		}
		I.pending_donor_drops.clear();
	}

	void begin_full_restyle() {
		if (full) {
			I.has_viewport_readers = false; // (the styles that read the size are made again below, and say so)
			I.pending_viewport_restyle = false;
			drop_shared_table(); // its donors are let go of, so the pool the styles of before move to frees them as the walk is done with them
			result.may_have_content_visibility = false;
			result.may_have_flows = false;
			result.may_have_resize = false;
			result.may_have_text_fx = false;
			result.may_have_blend = false;
			result.may_have_backdrop = false;
			result.may_have_abspos = false;
			result.may_have_counters = false;
			result.may_have_numbered_lists = false;
			// The styles of before stay for the pass, so a transition can start from them (Chrome transitions across any restyle).
			const bool keep_old = !I.suppress_transitions && result.styles.used_count() > 0;
			if (keep_old) {
				for (const StyleResult::PseudoStyle &ps : result.pseudo_styles) {
					if (ps.style_index >= 0 && result.styles.has_slot(ps.style_index) && result.styles.refs(ps.style_index) > 0) {
						result.styles.release(ps.style_index); // nothing compares with a pseudo-element's style of before
					}
				}
			}
			I.customs_subtree.clear(); // (every element is styled again below, and adds what it reads)
			I.customs_subtree_valid = I.skip_custom_subtrees && I.registered.is_empty();
			result.clear_styles(keep_old ? &I.prev_pool : nullptr);
			result.pseudo_styles.clear();
			result.pseudo_index.clear();
			result.pseudo_owners.clear();
			I.prev_index.clear();
			if (keep_old) {
				I.prev_index.resize(dom.size());
			}
			for (uint32_t i = 0; i < dom.size(); i++) {
				Node &fn = dom.get_mut(i);
				if (keep_old) {
					I.prev_index[i] = fn.type == NODE_ELEMENT ? fn.style_index : -1;
				}
				fn.style_index = -1;
			}
		}
	}

	void forget_stale_fingerprints() {
		if (I.fp_nodes.size() > 100000) {
			I.fp_reset_tables(); // The interned fingerprints of elements that are gone.
		}
	}

	void check_link_colors() {
		{
			// -webkit-link and -webkit-activelink read the body's link and alink attributes, which no cascade winner or fingerprint holds:
			// a change of them must not be answered with a style shared from before.
			uint64_t link_signature = 0;
			for (int k = 0; k < 3; k += 2) {
				const Color c = css_document_link_color(&dom, k);
				link_signature = link_signature * 1000003ull + uint64_t(c.to_rgba32());
			}
			if (link_signature != I.link_colors_signature) {
				I.link_colors_signature = link_signature;
				drop_shared_table();
				I.element_shares.clear();
			}
		}
	}

	void restyle_for_viewport() {
		if (I.pending_viewport_restyle) {
			// The size changed and no media query flipped: the elements whose style was computed from the size are computed again (what
			// inherits a value that moved restyles through the walk as for any change), and the shared styles that were made from the old
			// size are not handed out.
			I.pending_viewport_restyle = false;
			drop_shared_table();
			I.element_shares.clear();
			I.mark_viewport_readers(dom, result);
		}
	}

	// ---- The walk ----

	int32_t inherit_customs_to(NodeId p_node, int32_t p_slot, const Ref<CustomPropertyMap> &p_map) {
		return I.inherit_customs(dom, result, p_node, p_slot, p_map);
	}

	// A style made for a frame is known down from the nearest frame that has its fingerprint.
	uint32_t frame_fp(uint32_t p_frame) {
		uint32_t known = p_frame;
		while (!stack[known].fp_known) {
			known--; // (the document's is known)
		}
		for (; known < p_frame; known++) {
			stack[known + 1].fp = I.fp_node_for(dom, stack[known + 1].parent_node, stack[known].fp);
			stack[known + 1].fp_known = true;
		}
		return stack[p_frame].fp;
	}

	uint32_t child_fingerprint() {
		if (!have_fp) {
			child_fp = I.fp_node_for(dom, child, frame_fp(parent_frame));
			have_fp = true;
		}
		return child_fp;
	}

	// A selector that counts from the end reads the child list: when it changed, every child restyles. The Dom marks every sibling of a
	// child put in or taken from before the end, and only the neighbour of one at the end, which the selectors that count from the start
	// (:nth-child(), :first-child, + and ~) cannot see past.
	bool children_force(NodeId parent, bool force) {
		return force || (I.has_structural_from_end && (dom.get(parent).dirty & DIRTY_CHILDREN_CHANGED));
	}

	bool has_pseudo_styles(NodeId p_element) {
		// Asked of every element a walk visits: one lookup says no for those that never had a pseudo-element's style, not one per pseudo-element.
		if (!I.has_any_pseudo_rules() || !result.pseudo_owners.has(p_element)) {
			return false;
		}
		for (int pe = PSEUDO_ELEMENT_BEFORE; pe <= PSEUDO_ELEMENT_BACKDROP; pe++) {
			if (const int32_t *idx = result.pseudo_index.getptr((uint64_t(p_element) << 8) | uint64_t(pe))) {
				if (result.pseudo_styles[*idx].style_index >= 0) {
					return true;
				}
			}
		}
		return false;
	}

	uint16_t customs_bloom_of(NodeId p_node) {
		return p_node < I.customs_subtree.size() ? I.customs_subtree[p_node] : uint16_t(0);
	}

	void note_customs_reads(NodeId p_node, uint16_t p_bits) {
		for (NodeId n = p_node; n != INVALID_NODE && n != dom.get_document(); n = dom.get(n).parent) {
			if (n >= I.customs_subtree.size()) {
				const uint32_t old_size = I.customs_subtree.size();
				I.customs_subtree.resize(MAX(uint32_t(n) + 1, dom.size()));
				for (uint32_t i = old_size; i < I.customs_subtree.size(); i++) {
					I.customs_subtree[i] = 0;
				}
			}
			if ((I.customs_subtree[n] & p_bits) == p_bits && n != p_node) {
				break;
			}
			I.customs_subtree[n] |= p_bits;
		}
	}

	// Whether an element's map of custom properties is exactly what it inherits, whatever its parent's map becomes: it declares none, no
	// custom property is animating on it, and no @property is registered (which gives an element a map of its own).
	bool inherits_customs_only(NodeId p_node, int32_t p_slot) {
		if (!track_customs || !result.styles.has_slot(p_slot) || (result.styles.entry(p_slot).uses_customs & CUSTOMS_ANY)) {
			return false;
		}
		return !element_animates_customs(I.anims.getptr(p_node));
	}

	// Whether inline values a script wrote are all there is to style, and they are patched: the walk down to them has nothing else to do.
	bool patch_inline_only() {
		if (full || dom.has_mod_boxes || !I.prev_index.is_empty()) {
			return false;
		}
		LocalVector<NodeId> written;
		for (const NodeId id : dom.get_dirty_nodes()) {
			const Node &n = dom.get(id);
			const uint8_t bits = n.dirty & STYLE_BITS;
			if (n.type == NODE_FREE || !bits || (n.type != NODE_ELEMENT && n.type != NODE_DOCUMENT)) {
				continue;
			}
			if ((bits & (DIRTY_SUBTREE_STYLE | DIRTY_CHILDREN_CHANGED)) || (n.type == NODE_ELEMENT && n.style_index < 0)) {
				return false;
			}
			if (bits & DIRTY_STYLE) {
				if (n.type != NODE_ELEMENT || !n.style_inline_only || n.parent == INVALID_NODE || dom.get(n.parent).style_index < 0) {
					return false;
				}
				written.push_back(id);
			}
		}
		for (const NodeId id : written) {
			child = id;
			slot = dom.get(id).style_index;
			patch_diff = 0;
			// (What hit testing prunes by stays: css_patch_property() does not make a transform come or go.)
			if (!I.patch_inline(dom, id, &result.styles[dom.get(dom.get(id).parent).style_index], result, patch_diff)) {
				// The walk finds the bits that are still there. A value written before the one that could not be is in the style by now, so the
				// walk will not see it as a change: what it changed is said here.
				diff = patch_diff;
				mark_dirty_from_diff();
				diff = 0;
				patch_diff = 0;
				return false;
			}
			patch_inline_style();
			dom.get_mut(id).dirty &= ~DIRTY_STYLE;
		}
		for (const NodeId id : dom.get_dirty_nodes()) {
			Node &n = dom.get_mut(id);
			if (n.type == NODE_ELEMENT || n.type == NODE_DOCUMENT) {
				n.dirty &= ~STYLE_BITS;
				n.style_structural = false;
			}
		}
		return true;
	}

	// Starts the walk: the frame of the document, and the filter the selectors read the ancestors from.
	void start_walk() {
		I.customs_moves.clear(); // (Task 684: elements that read no custom property and sit on one shared style take the same new inherited map, Impl::inherit_customs)
		track_customs = I.skip_custom_subtrees && I.registered.is_empty();
		if (!track_customs) {
			I.customs_subtree_valid = false; // (not kept up to date: nothing is skipped on it until a full restyle makes it again)
		}
		can_skip_customs = track_customs && I.customs_subtree_valid;
		doc = dom.get_document();
		{
			Node &dn = dom.get_mut(doc);
			bool force = children_force(doc, full);
			const bool subtree = (dn.dirty & DIRTY_SUBTREE_STYLE) != 0;
			dn.dirty &= ~STYLE_BITS;
			dn.style_structural = false;
			stack.push_back({ doc, dn.first_child, -1, force || subtree, false, subtree, false, 0, true, false });
		}
		I.filter = AncestorFilter();
	}

	void walk() {
		while (!stack.is_empty()) {
			if (UpdateBudget::exceeded()) {
				break; // The view discards this update (view/html_view.cpp); what is half styled is never laid out.
			}
			Frame &top = stack[stack.size() - 1];
			if (top.next == INVALID_NODE) {
				leave_frame(top);
				continue;
			}
			child = top.next;
			top.next = dom.get(child).next_sibling;
			if (!child_asks_for_a_visit(top)) {
				continue;
			}
			begin_visit(top);
			visit();
		}
	}

	void leave_frame(const Frame &top) {
		if (top.bloom) {
			const Node &pn = dom.get(top.parent_node);
			I.filter.remove(hash_tag(pn.tag));
			if (pn.id != StringName()) {
				I.filter.remove(hash_id(I.quirk_name(pn.id)));
			}
			for (const StringName &c : pn.classes) {
				I.filter.remove(hash_class(I.quirk_name(c)));
			}
		}
		stack.resize(stack.size() - 1);
	}

	// A child nothing is asked of (no bit, a style, no force from above) takes no more than the one read of its node.
	bool child_asks_for_a_visit(const Frame &top) {
		const Node &q = dom.get(child);
		if (q.type != NODE_ELEMENT) {
			return false;
		}
		// A child nothing is asked of (no bit, a style, no force from above) takes no more than the one read of its node.
		if (!top.force && !force_below && !top.subtree && q.style_index >= 0 && !(q.dirty & STYLE_BITS)) {
			return false;
		}
		return true;
	}

	// What the element is and what it had, and whether it has to be styled again.
	void begin_visit(const Frame &top) {
		Node &cn = dom.get_mut(child);
		I.walk_children++;
		parent_force = top.force || force_below;
		parent_slot = top.slot;
		parent_node = top.parent_node;
		parent_subtree = top.subtree;
		parent_pos_changed = top.pos_changed;
		parent_siblings_changed = top.siblings_changed;
		parent_customs_only = top.customs_only;
		parent_customs_bloom = top.customs_bloom;
		parent_frame = stack.size() - 1;
		fp_enabled = I.sharing_enabled && I.fp_ok;
		child_fp = 0;
		have_fp = false;
		dirty_bits = cn.dirty;
		child_dirty = (dirty_bits & DIRTY_CHILD_STYLE) != 0;
		need = parent_force || (dirty_bits & DIRTY_STYLE) || cn.style_index < 0;
		changed = false;
		inherits_changed = true; // Do the children have to recompute because of what this element's style became?
		root_overflow_flip = false; // The root's overflow turned visible or stopped being: its children restyle (the body's depends on it).
		container_restyle = false; // The element became, stopped being or changed as a query container: its subtree restyles.
		slot = cn.style_index;
		was_styled = result.styles.has_slot(slot);
		old_display = was_styled ? result.styles[slot].display : DISPLAY_INLINE;
		old_hit_special = was_styled && result.styles[slot].hit_special(); // (hit testing prunes by it: moves I.hit_stamp below)
		customs_only = false; // This element's children recompute only because of custom properties.
		customs_bloom = 0; // ... and the custom properties that moved.
		patch_diff = 0; // what the inline values written straight into the style changed
		skip_subtree = false; // task 771: nothing below this element reads what changed, so the walk does not go below it
	}

	// ---- One element ----

	void visit() {
		if (inherits_stale_customs()) {
			inherit_stale_customs();
		}
		if (customs_only_applies()) {
			restyle_customs_only();
		} else if (inline_patch_applies()) {
			patch_inline_style();
		} else if (need) {
			restyle_element();
		}
		release_previous_style();
		note_hit_special();
		note_element_customs_reads();
		visit_children();
	}

	// A walk went below this element before and left it, and what is below it, on a map its parent has since changed (a subtree no element of
	// which read what changed was not visited).
	bool inherits_stale_customs() {
		return !need && can_skip_customs && !(dom.has_mod_boxes && confined_picker_box(dom, child) != INVALID_NODE) && !force_below && !(dirty_bits & DIRTY_STYLE) && slot >= 0 && parent_slot >= 0 && inherits_customs_only(child, slot) && result.styles[slot].custom_properties != result.styles[parent_slot].custom_properties && !has_pseudo_styles(child);
	}

	void inherit_stale_customs() {
		// A walk went below this element before and left it, and what is below it, on a map its parent has since changed (a subtree no
		// element of which read what changed was not visited): what it inherits is its parent's map, whatever it was left with. It takes
		// it now, with the elements below left as they are: each is given its map the same way when the walk reaches it.
		slot = inherit_customs_to(child, slot, result.styles[parent_slot].custom_properties);
		I.custom_stale_fixed++;
	}

	bool customs_only_applies() {
		return need && parent_customs_only && !(dom.has_mod_boxes && confined_picker_box(dom, child) != INVALID_NODE) && !force_below && !(dirty_bits & DIRTY_STYLE) && slot >= 0 && parent_slot >= 0 && I.registered.is_empty() && (result.styles.entry(slot).uses_customs & (CUSTOMS_ANY | parent_customs_bloom)) == 0 && !has_pseudo_styles(child);
	}

	// The element reads no custom property and its cascade is unchanged: its style differs from before only by the map of custom properties it
	// inherits.
	void restyle_customs_only() {
		const Ref<CustomPropertyMap> inherited = result.styles[parent_slot].custom_properties;
		if (result.styles[slot].custom_properties != inherited) {
			slot = inherit_customs_to(child, slot, inherited);
		}
		customs_only = true;
		customs_bloom = parent_customs_bloom; // (its map is its parent's, so what moved in it is what moved in the parent's)
		if (can_skip_customs && !(parent_customs_bloom & CUSTOMS_ANY) && !(dirty_bits & STYLE_BITS) && (customs_bloom_of(child) & (CUSTOMS_ANY | parent_customs_bloom)) == 0 && inherits_customs_only(child, slot)) {
			skip_subtree = true;
		}
	}

	// A script wrote only inline values: they are patched into the style, and the cascade is not run again. (Has the side effect of patching.)
	bool inline_patch_applies() {
		return need && !parent_force && dom.get(child).style_inline_only && was_styled && parent_slot >= 0 && !(dirty_bits & (DIRTY_SUBTREE_STYLE | DIRTY_CHILDREN_CHANGED)) && I.patch_inline(dom, child, &result.styles[parent_slot], result, patch_diff);
	}

	void patch_inline_style() {
		I.restyled_elements++;
		I.patched_elements++;
		slot = dom.get(child).style_index; // a shared style was copied first
		if (patch_diff & STYLE_DIFF_LAYOUT) {
			const Node &pn = dom.get(child);
			const uint8_t one = I.patched_width_only ? LAYOUT_ONE_WIDTH : (I.patched_grow_only ? LAYOUT_ONE_GROW : LAYOUT_ONE_NONE);
			const uint8_t one_value = !(pn.dirty & (DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST)) || pn.layout_one_value == one ? one : (uint8_t)LAYOUT_ONE_NONE;
			const bool geometry_only = !(patch_diff & STYLE_DIFF_LAYOUT_SHAPE) && (!(pn.dirty & (DIRTY_LAYOUT_SELF | DIRTY_CHILD_LIST)) || pn.layout_geometry_only);
			dom.mark_dirty(child, DIRTY_LAYOUT | DIRTY_PAINT);
			dom.get_mut(child).layout_one_value = one_value;
			dom.get_mut(child).layout_geometry_only = geometry_only;
		} else if (patch_diff & STYLE_DIFF_CONTAINING) {
			dom.mark_containing_dirty(child);
		} else if (patch_diff & STYLE_DIFF_PAINT) {
			if (I.patched_moved_only && patch_diff == (STYLE_DIFF_PAINT | STYLE_DIFF_MOVED)) {
				dom.mark_paint_moved(child); // only the transform: the display list moves the recorded layer
			} else {
				dom.mark_dirty(child, DIRTY_PAINT);
			}
		}
		if (patch_diff & STYLE_DIFF_MOVED) {
			dom.mark_transform_moved(child);
		}
		any_change = any_change || patch_diff != 0;
		need = false; // nothing a child inherits or matches changed
	}

	// The whole of the style is made again: from the style of an element or donor the same cascade gives, or worked out.
	void restyle_element() {
		I.restyled_elements++;
		pick_parent_style();
		decide_sharing();
		share_by_fingerprint();
		sibling_steps_before = css_selector_sibling_combinator_steps();
		if (!took_share) {
			cascade_style();
		}
		if (!parent_style && I.root_font_size != old_root_fs) {
			force_below = true;
		}
		had_old = slot >= 0;
		diff = patch_diff;
		if (adopt_slot >= 0) {
			take_donor_style();
		} else {
			store_computed_style();
		}
		restyle_pseudo_elements();
		record_element_share();
		mark_dirty_from_diff();
	}

	// The style of the parent the element inherits from (the picker's, for the options of a customizable select), and whether the style can be shared.
	void pick_parent_style() {
		parent_style = parent_slot >= 0 ? &result.styles[parent_slot] : nullptr;
		parent_kw = parent_slot >= 0 ? (int)result.styles.entry(parent_slot).keyword : 3;
		old_root_fs = I.root_font_size;
		kw = 3;
		share_key = 0;
		shareable = parent_style && !I.has_attr_function && !(dom.get(child).state & STATE_TOP_LAYER) && !dom.get(child).mod_box && dom.get(child).tag != body_tag(); // its position is forced; a body has no sibling to share with (task 738: its donor was a second 6 KB copy)
		if (unlikely(dom.has_mod_boxes) && parent_style && dom.get(child).internal && dom.get(child).tag == SNAME("-godot-pe-picker")) {
			// A confined mod's picker inherits what the component's own slot does, not what the mod set on its control (task 924).
			const NodeId box = confined_picker_box(dom, child);
			const int game_slot = box == INVALID_NODE ? -1 : dom.get(dom.get(box).parent).style_index;
			if (game_slot >= 0) {
				parent_style = &result.styles[game_slot];
				parent_kw = (int)result.styles.entry(game_slot).keyword;
				shareable = false;
			}
		}
		if (parent_style && dom.get(parent_node).tag == SNAME("select") && !dom.get(parent_node).internal) {
			static const StringName option_tag("option"), optgroup_tag("optgroup");
			const StringName &ct = dom.get(child).tag;
			if (!dom.get(child).internal && (ct == option_tag || ct == optgroup_tag)) {
				// Options of a select whose picker is customizable (base-select) are inside it: its colour, font and text
				// properties reach them, as Blink's ::picker(select) does.
				if (I.picker_parent_select != parent_node || I.picker_parent_class != result.styles.entry(parent_slot).klass) {
					I.picker_parent_select = parent_node;
					I.picker_parent_class = result.styles.entry(parent_slot).klass;
					I.picker_parent_used = false;
					for (NodeId pk = dom.get(parent_node).first_child; pk != INVALID_NODE; pk = dom.get(pk).next_sibling) {
						if (dom.get(pk).internal && dom.get(pk).tag == SNAME("-godot-pe-picker")) {
							CascadeResult picker_cascade;
							const ComputedStyle *picker_from = parent_style;
							int picker_from_kw = parent_kw;
							const NodeId box = unlikely(dom.has_mod_boxes) ? confined_picker_box(dom, pk) : INVALID_NODE;
							const int game_slot = box == INVALID_NODE ? -1 : dom.get(dom.get(box).parent).style_index;
							if (game_slot >= 0) {
								picker_from = &result.styles[game_slot];
								picker_from_kw = (int)result.styles.entry(game_slot).keyword;
							}
							I.collect_matches(dom, pk, PSEUDO_ELEMENT_NONE, &I.filter, picker_cascade, picker_from);
							I.compute_style(dom, pk, picker_from, picker_from_kw, PSEUDO_ELEMENT_NONE, picker_cascade, I.picker_parent_style_ref(), I.picker_parent_kw);
							// (A confined mod's options never inherit from its select.)
							I.picker_parent_used = box != INVALID_NODE || I.picker_parent_style_ref().appearance == 2;
							break;
						}
					}
				}
				if (I.picker_parent_used) {
					parent_style = &I.picker_parent_style_ref();
					parent_kw = I.picker_parent_kw;
					shareable = false;
				}
			}
		}
	}

	void decide_sharing() {
		// `inherit` on a property that does not inherit reads the parent's computed value, which the share key holds as the
		// parent's style class (a class names exactly one computed style), so it does not stop sharing. (The first version
		// of sharing refused on it, and the UA stylesheet's `vertical-align: inherit` made that every page.)
		if (shareable) {
			const ElementAnim *custom_anim = I.anims.getptr(child);
			shareable = !custom_anim || custom_anim->custom_applied.is_empty(); // Its animated custom properties make its style its own.
		}
		// An element with a `style` attribute takes part in sharing by its cascade (the attribute's text is in the key), not by its
		// fingerprint, which holds nothing of it. One a script writes to has a style of its own: it is about to change again.
		inline_hash = 0;
		if (shareable) {
			static const StringName style_attribute("style");
			// (one a typed write left without its text has a style of its own, as the comment says, and its text is not made for this)
			const bool lazy_text = dom.is_style_text_lazy(child);
			const String *inline_style = lazy_text ? nullptr : dom.get_attribute(child, style_attribute);
			if (lazy_text) {
				shareable = false;
			} else if (inline_style && !inline_style->is_empty()) {
				// Both hashes: String's alone gives texts that differ in two neighboring characters the same value too easily.
				const uint32_t mixed = hash_murmur3_buffer(inline_style->ptr(), inline_style->length() * sizeof(char32_t));
				inline_hash = MAX(inline_style->hash64() * 0x9E3779B97F4A7C15ull ^ ((uint64_t)mixed << 32 | mixed), 1u); // 0: none
				shareable = I.sharing_enabled && (!was_styled || parent_force);
			}
		}
		if (shareable) {
			static const StringName lang_attribute("lang");
			shareable = !dom.has_attribute(child, lang_attribute); // its language is its own
		}
		style_class = 0;
		uses_customs = 0; // the custom properties it reads (cascade_uses_customs())
		reads_vp = false; // computing the style read the size of the viewport (the slot says so)
		// A style the element can take whole, from a donor of the pool, when nothing below would change it: no animation entry
		// (transitions, animations, script animations, animated custom properties), none declared, not the body (its overflow goes
		// to the viewport). @starting-style only matters to an element that animates, which this is not.
		adopt_slot = -1;
		adopt_possible_for_new = false; // a style computed here would be adoptable: it is registered as the donor itself
	}

	// A style that declares transitions is taken too while nothing can start from the change (task 685): the style of the element
	// before it (or the one a full restyle kept for it) has the same transitioned values, and @starting-style is not in play.
	bool adoptable(const ComputedStyle &p_style) {
		if (!I.pooling_enabled || !p_style.animations.is_empty() || I.anims.getptr(child) || dom.get(child).tag == body_tag()) {
			return false;
		}
		if (p_style.transitions.is_empty()) {
			return true;
		}
		// @starting-style: the built-in sheet's are for the media controls' parts; any other sheet's may be for this element.
		if (I.has_author_starting_rules || (I.has_starting_rules && dom.get(child).internal) || html_ui_animation_legacy_for_test()) {
			return false;
		}
		const ComputedStyle *before = slot >= 0 ? &result.styles[slot] : (child < I.prev_index.size() ? I.prev_pool.get_or_null(I.prev_index[child]) : nullptr);
		return !I.anim_change_may_start(before, p_style);
	}

	// A hit of the sharing table: the donor's slot, when the entry is still true.
	int32_t find_donor(uint64_t p_key) {
		StyleEngine::Impl::SharedStyle *hit = I.shared_styles.getptr(p_key);
		if (hit && hit->epoch == result.styles.epoch() && result.styles.is_donor_for(hit->slot, p_key)) {
			hit->stamp = ++I.share_tick;
			return hit->slot;
		}
		return -1;
	}

	void take_donor(int32_t p_donor) {
		const StylePool::Entry &de = result.styles.entry(p_donor);
		kw = de.keyword;
		style_class = de.klass;
		uses_customs = de.uses_customs;
		reads_vp = de.reads_viewport;
		if (adoptable(*de.style)) {
			adopt_slot = p_donor;
		} else {
			ns() = *de.style;
		}
	}

	// Fingerprint sharing: an element every selector reads the same as one already styled, under the same parent
	// style, takes its style without matching any selector.
	// Container queries read the size of a container, which no fingerprint holds: with any, every element matches.
	void share_by_fingerprint() {
		fp_active = shareable && inline_hash == 0 && fp_enabled && !I.has_container_rules && !I.has_cq_units;
		element_key = 0;
		took_share = false;
		if (fp_active) {
			element_key = (uint64_t(child_fingerprint()) << 32) | uint64_t(result.styles.entry(parent_slot).klass);
			StyleEngine::Impl::ElementShare *es = I.element_shares.getptr(element_key);
			if (es && !es->sibling_dependent && es->root_font_size == I.root_font_size && es->parent_kw == parent_kw) {
				const int32_t donor = find_donor(es->share_key);
				if (donor >= 0) {
					es->stamp = ++I.share_tick;
					take_donor(donor);
					took_share = true;
					I.sharing_stats.shared++;
				}
			}
		}
	}

	// Matches the selectors for the element, and takes a donor of the same cascade or works the style out.
	void cascade_style() {
		collect_cascade();
		share_by_cascade();
		compute_new_style();
	}

	void collect_cascade() {
		I.sharing_stats.cascaded++;
		(*I.cascade_ptr).clear();
		I.collect_matches(dom, child, PSEUDO_ELEMENT_NONE, &I.filter, (*I.cascade_ptr), parent_style);
		if (StyleEngine::Impl::InlineEntry *ie = I.inline_cache.is_empty() ? nullptr : I.inline_cache.getptr(child)) {
			ie->won.clear();
			for (const ExpandedDecl &d : ie->set.decls) {
				if (d.prop < CSS_PROP_LONGHAND_COUNT && (*I.cascade_ptr).winners[d.prop].decl == &d) {
					const CssProp physical = css_logical_to_physical((CssProp)d.prop, false, 0);
					if (physical == (CssProp)d.prop && !I.important_logical) {
						ie->won.push_back(d.prop);
					}
				}
			}
		}
		if ((*I.cascade_ptr).revert_layer_seen) {
			shareable = false;
		}
		if (shareable && I.has_cq_units && I.cascade_uses_cq((*I.cascade_ptr))) {
			shareable = false;
		}
	}

	// Style sharing: same winners, same parent style class, same root font size: same computed style.
	void share_by_cascade() {
		if (shareable) {
			share_key = I.cascade_signature((*I.cascade_ptr), inline_hash) * 0x9E3779B97F4A7C15ull + (uint64_t)result.styles.entry(parent_slot).klass * 0xC2B2AE3D27D4EB4Full + (uint64_t)hash_murmur3_one_float(I.root_font_size) + ((uint64_t)parent_kw << 56);
			if ((*I.cascade_ptr).tree_counts & (CSS_TREE_INDEX | CSS_TREE_COUNT)) {
				// sibling-index() and sibling-count(): two elements share a style when the numbers a declaration reads are the same too (every
				// item of a list for sibling-count() alone; the items at one place of lists that are alike for sibling-index()).
				DomTreeCounts counts(&dom, child, I.tree_memo);
				const uint64_t index = ((*I.cascade_ptr).tree_counts & CSS_TREE_INDEX) ? (uint64_t)counts.sibling_index() : 0;
				const uint64_t count = ((*I.cascade_ptr).tree_counts & CSS_TREE_COUNT) ? (uint64_t)counts.sibling_count() : 0;
				share_key = (share_key ^ ((index << 32) | count)) * 0xFF51AFD7ED558CCDull + 0x2545F4914F6CDD1Dull;
			}
			const int32_t donor = find_donor(share_key);
			if (donor >= 0) {
				take_donor(donor);
			} else if (inline_hash != 0 && !I.inline_share_seen.has(share_key)) {
				if (I.inline_share_seen.size() > 4096) {
					I.inline_share_seen.clear();
				}
				I.inline_share_seen.insert(share_key);
				shareable = false; // the first of its kind, and perhaps the only one
			}
		}
	}

	void compute_new_style() {
		const bool got_donor = style_class != 0;
		uses_customs = got_donor ? uses_customs : cascade_uses_customs((*I.cascade_ptr));
		if (!got_donor) {
			{
				ElementReadScope<StyleEngine::Impl> reads(I, reads_vp);
				I.compute_style(dom, child, parent_style, parent_kw, PSEUDO_ELEMENT_NONE, (*I.cascade_ptr), ns(), kw);
			}
			style_class = I.next_style_class++;
			if ((*I.cascade_ptr).tree_counts & 4) {
				shareable = false; // a var() brought sibling-index() in: what it gave is this element's
			}
			if (shareable) {
				if (adoptable(ns())) {
					adopt_possible_for_new = true; // the element's own slot becomes the donor, below
				} else {
					// Its style is changed from here on (an animation, the body's overflow): the siblings take this one.
					I.trim_shared_styles(result.styles, dom.size());
					const int32_t donor = result.styles.add_donor(ns(), share_key);
					result.styles.klass(donor) = style_class;
					result.styles.keyword(donor) = (uint8_t)kw;
					result.styles.uses_customs(donor) = uses_customs;
					result.styles.reads_viewport(donor) = reads_vp;
					StyleEngine::Impl::SharedStyle &entry = I.shared_styles[share_key];
					entry.slot = donor;
					entry.epoch = result.styles.epoch();
					entry.stamp = ++I.share_tick;
				}
			}
		}
	}

	// The element is on the style of a donor: nothing to compute, copy or compare field by field when it is on it already.
	void take_donor_style() {
		Node &cn = dom.get_mut(child);
		const ComputedStyle &ds = result.styles[adopt_slot];
		if (I.has_starting_rules && !I.suppress_transitions) {
			const uint64_t once_key = (uint64_t(cn.generation) << 32) | uint64_t(child); // (what the @starting-style block below keeps)
			if (!I.styled_once.has(once_key)) {
				if (I.styled_once.size() > 4 * dom.size() + 1024) {
					I.styled_once.clear();
				}
				I.styled_once.insert(once_key);
			}
		}
		if (I.note_container(child, ds) && (I.has_container_rules || I.has_cq_units)) {
			container_restyle = true;
		}
		root_overflow_flip = had_old && dom.get(child).parent == doc && ((result.styles[slot].overflow_x == OVERFLOW_VISIBLE && result.styles[slot].overflow_y == OVERFLOW_VISIBLE) != (ds.overflow_x == OVERFLOW_VISIBLE && ds.overflow_y == OVERFLOW_VISIBLE));
		if (had_old) {
			if (slot != adopt_slot) {
				const ComputedStyle &old_style = result.styles[slot];
				diff |= css_diff_styles(old_style, ds);
				bool only_custom = false;
				const bool inherit_keyword_differs = diff != 0 && (I.has_inherit_keyword || (I.inherit_known != 0 && I.inherit_props_differ(old_style, ds)));
				inherits_changed = diff != 0 && (inherit_keyword_differs || old_style.display != ds.display || I.inherited_differs(old_style, ds, &only_custom));
				customs_only = inherits_changed && only_custom && !inherit_keyword_differs;
				customs_bloom = customs_only ? custom_map_changes(old_style.custom_properties, ds.custom_properties, I.custom_changes_memo) : 0;
				result.styles.retain(adopt_slot);
				result.move_to_slot(dom, child, adopt_slot);
				slot = adopt_slot;
			} else {
				inherits_changed = false;
			}
		} else {
			diff = STYLE_DIFF_LAYOUT_BOXES | STYLE_DIFF_PAINT;
			result.styles.retain(adopt_slot);
			cn.style_index = adopt_slot;
			slot = adopt_slot;
		}
		result.note_style(ds);
	}

	void store_computed_style() {
		settle_transitions_and_containers();
		propagate_body_overflow();
		put_style_in_slot();
	}

	void settle_transitions_and_containers() {
		Node &cn = dom.get_mut(child);
		// The style it had before a full restyle took them all: the before-change style of its transitions.
		const ComputedStyle *prev_old = (!had_old && child < I.prev_index.size()) ? I.prev_pool.get_or_null(I.prev_index[child]) : nullptr;
		// @starting-style: the first style of an element, and the first one after display: none, is changed from the style the
		// @starting-style rules give, so a transition runs from it (CSS Transitions 2, section 2.2).
		ComputedStyle &starting_style = scratch.starting(); // (compute_style() writes it whole, and it is read only after)
		bool from_starting = false;
		if (I.has_starting_rules && !I.suppress_transitions) {
			const uint64_t once_key = (uint64_t(cn.generation) << 32) | uint64_t(child);
			const bool first = !I.styled_once.has(once_key);
			if (first) {
				if (I.styled_once.size() > 4 * dom.size() + 1024) {
					I.styled_once.clear();
				}
				I.styled_once.insert(once_key);
			}
			const ComputedStyle *was = had_old ? &result.styles[slot] : prev_old;
			from_starting = (first && !was) || (was && was->display == DISPLAY_NONE && ns().display != DISPLAY_NONE);
			if (from_starting && ns().display != DISPLAY_NONE) {
				CascadeResult *leased = cascade_scratch_take();
				CascadeResult &starting_cascade = *leased;
				I.collect_matches(dom, child, PSEUDO_ELEMENT_NONE, &I.filter, starting_cascade, parent_style, true);
				int starting_kw = kw;
				ElementReadScope<StyleEngine::Impl> reads(I, reads_vp);
				I.compute_style(dom, child, parent_style, parent_kw, PSEUDO_ELEMENT_NONE, starting_cascade, starting_style, starting_kw);
				if (ElementAnim *running = I.anims.getptr(child)) {
					running->base = starting_style;
				}
				cascade_scratch_give(leased);
			} else {
				from_starting = false;
			}
		}
		if (from_starting) {
			I.anim_style_changed(dom, child, parent_style, &starting_style, ns(), true);
		} else {
			const ComputedStyle *was = had_old ? &result.styles[slot] : prev_old;
			I.anim_style_changed(dom, child, parent_style, was, ns(), was != nullptr);
		}
		I.anim_refresh_custom(dom, child, parent_style, parent_kw, (*I.cascade_ptr), ns(), kw);
		if (adopt_possible_for_new && I.anims.getptr(child)) {
			adopt_possible_for_new = false; // it declares transitions and one started after all: the style is its own
		}
		// Query containers: record this element's type, names and font size after animations/transitions settle its
		// displayed display (an allow-discrete transition leaving display: none keeps it a container until it hides).
		if (I.note_container(child, ns()) && (I.has_container_rules || I.has_cq_units)) {
			container_restyle = true;
		}
		if (const ElementAnim *running = I.anims.getptr(child)) {
			if (!running->transitions.is_empty() || !running->animations.is_empty()) {
				style_class = I.next_style_class++; // Transitions and animations made it its own.
			}
		}
	}

	void propagate_body_overflow() {
		// Overflow: propagation to the viewport. The body's overflow belongs to the viewport when the root's own is visible, and the
		// body itself is then used as overflow: visible (the root's is dealt with where the viewport's overflow is read).
		ns().overflow_propagated = false;
		if (parent_style && dom.get(child).tag == body_tag() && dom.get(parent_node).parent == doc && child == dom.get_body() && parent_style->overflow_x == OVERFLOW_VISIBLE && parent_style->overflow_y == OVERFLOW_VISIBLE && ns().display != DISPLAY_NONE && (ns().overflow_x != OVERFLOW_VISIBLE || ns().overflow_y != OVERFLOW_VISIBLE)) {
			ns().overflow_propagated = true;
			ns().propagated_overflow_x = ns().overflow_x;
			ns().propagated_overflow_y = ns().overflow_y;
			ns().overflow_x = OVERFLOW_VISIBLE;
			ns().overflow_y = OVERFLOW_VISIBLE;
		}
	}

	void put_style_in_slot() {
		Node &cn = dom.get_mut(child);
		// The root's overflow turning visible, or not, changes which of the two the viewport takes it from.
		root_overflow_flip = had_old && dom.get(child).parent == doc && ((result.styles[slot].overflow_x == OVERFLOW_VISIBLE && result.styles[slot].overflow_y == OVERFLOW_VISIBLE) != (ns().overflow_x == OVERFLOW_VISIBLE && ns().overflow_y == OVERFLOW_VISIBLE));
		if (had_old) {
			diff |= css_diff_styles(result.styles[slot], ns());
			bool only_custom = false;
			const bool inherit_keyword_differs = diff != 0 && (I.has_inherit_keyword || (I.inherit_known != 0 && I.inherit_props_differ(result.styles[slot], ns())));
			inherits_changed = diff != 0 && (inherit_keyword_differs || result.styles[slot].display != ns().display || I.inherited_differs(result.styles[slot], ns(), &only_custom));
			customs_only = inherits_changed && only_custom && !inherit_keyword_differs;
			customs_bloom = customs_only ? custom_map_changes(result.styles[slot].custom_properties, ns().custom_properties, I.custom_changes_memo) : 0;
			result.note_style(ns());
			if (adopt_possible_for_new && (result.styles.refs(slot) > 1 || result.styles.is_donor(slot))) {
				// It becomes the donor, which is never written: a slot the element has to itself and that nobody hands out is
				// written in place (the boxes keep its address), any other is not.
				const int32_t fresh = result.styles.add(std::move(ns()));
				result.move_to_slot(dom, child, fresh);
				slot = fresh;
			} else {
				*result.writable(dom, child) = std::move(ns());
				slot = dom.get(child).style_index; // a shared style was copied first
			}
		} else {
			diff = STYLE_DIFF_LAYOUT_BOXES | STYLE_DIFF_PAINT;
			result.note_style(ns());
			slot = result.styles.add(std::move(ns()));
			cn.style_index = slot;
		}
		result.styles.keyword(slot) = (uint8_t)kw;
		result.styles.klass(slot) = style_class;
		result.styles.uses_customs(slot) = uses_customs;
		result.styles.reads_viewport(slot) = reads_vp;
		if (reads_vp) {
			I.has_viewport_readers = true;
		}
		if (adopt_possible_for_new) {
			I.trim_shared_styles(result.styles, dom.size());
			result.styles.make_donor(slot, share_key);
			StyleEngine::Impl::SharedStyle &entry = I.shared_styles[share_key];
			entry.slot = slot;
			entry.epoch = result.styles.epoch();
			entry.stamp = ++I.share_tick;
		}
	}

	// Pseudo-elements: skipped on display: none elements (they generate no boxes; on-demand readers compute them if asked).
	void restyle_pseudo_elements() {
		if (I.skip_hidden_subtrees && result.styles[slot].display == DISPLAY_NONE) {
			if (I.clear_pseudo_styles(result, child)) {
				diff |= STYLE_DIFF_LAYOUT_BOXES | STYLE_DIFF_PAINT;
				I.hit_stamp++; // (a pseudo-element's box had a style: it may have been one hit testing prunes by)
			}
		} else {
			// The pseudo-elements the element has a rule for (none, for most): the others are not looked for.
			const uint32_t pseudo_mask = I.pseudo_candidates_mask(dom, child);
			for (int pe = PSEUDO_ELEMENT_BEFORE; pe <= PSEUDO_ELEMENT_BACKDROP; pe++) {
				uint64_t key = (uint64_t(child) << 8) | uint64_t(pe);
				const int32_t *existing = result.pseudo_index.is_empty() ? nullptr : result.pseudo_index.getptr(key);
				bool present = false;
				// ::backdrop only exists on an element in the top layer.
				if (I.has_pseudo_rules[pe] && (pseudo_mask & (1u << pe)) && (pe != PSEUDO_ELEMENT_BACKDROP || (dom.get(child).state & STATE_TOP_LAYER))) {
					(*I.cascade_ptr).clear();
					I.collect_matches(dom, child, (PseudoElement)pe, &I.filter, (*I.cascade_ptr), &result.styles[slot]);
					if (pe == PSEUDO_ELEMENT_FIRST_LINE || pe == PSEUDO_ELEMENT_FIRST_LETTER) {
						// Only a few properties apply to the first line and the first letter (CSS Pseudo 4, sections 3.1 and 3.2).
						first_part_filter((*I.cascade_ptr), pe == PSEUDO_ELEMENT_FIRST_LETTER);
					}
					if (!(*I.cascade_ptr).touched.is_empty()) {
						ComputedStyle ps;
						int pkw = 0;
						bool pseudo_reads = false;
						{
							ElementReadScope<StyleEngine::Impl> reads(I, pseudo_reads);
							I.compute_style(dom, child, &result.styles[slot], kw, (PseudoElement)pe, (*I.cascade_ptr), ps, pkw);
						}
						if (pseudo_reads) {
							I.has_viewport_readers = true;
						}
						if ((pe != PSEUDO_ELEMENT_BEFORE && pe != PSEUDO_ELEMENT_AFTER) || !ps.content_none) {
							present = true;
							if (existing && result.pseudo_styles[*existing].style_index >= 0) {
								result.pseudo_styles.write[*existing].declared = (*I.cascade_ptr).touched;
								int32_t ps_slot = result.pseudo_styles[*existing].style_index;
								if (result.styles[ps_slot].hit_special() != ps.hit_special()) {
									I.hit_stamp++;
								}
								{
									// (A pseudo-element's box is built from its own style: a change of it is never one of geometry alone for the element.)
									const uint8_t ps_diff = css_diff_styles(result.styles[ps_slot], ps);
									diff |= (ps_diff & STYLE_DIFF_LAYOUT) ? (ps_diff | STYLE_DIFF_LAYOUT_SHAPE) : ps_diff;
								}
								result.note_style(ps);
								result.styles.write(ps_slot) = ps;
								result.styles.klass(ps_slot) = I.next_style_class++;
								result.styles.uses_customs(ps_slot) = 0;
								result.styles.reads_viewport(ps_slot) = pseudo_reads;
							} else {
								result.note_style(ps);
								if (ps.hit_special()) {
									I.hit_stamp++;
								}
								const int32_t ps_slot = result.styles.add(ps);
								result.styles.keyword(ps_slot) = (uint8_t)pkw;
								result.styles.klass(ps_slot) = I.next_style_class++;
								result.styles.uses_customs(ps_slot) = 0;
								result.styles.reads_viewport(ps_slot) = pseudo_reads;
								if (existing) {
									result.pseudo_styles.write[*existing].style_index = ps_slot;
									result.pseudo_styles.write[*existing].declared = (*I.cascade_ptr).touched;
								} else {
									StyleResult::PseudoStyle entry;
									entry.element = child;
									entry.which = (PseudoElement)pe;
									entry.style_index = ps_slot;
									entry.declared = (*I.cascade_ptr).touched;
									result.pseudo_index[key] = result.pseudo_styles.size();
									result.pseudo_styles.push_back(entry);
									result.pseudo_owners.insert(child);
								}
								diff |= STYLE_DIFF_LAYOUT_BOXES | STYLE_DIFF_PAINT;
							}
						}
					}
				}
				if (!present && existing && result.pseudo_styles[*existing].style_index >= 0) {
					if (result.styles[result.pseudo_styles[*existing].style_index].hit_special()) {
						I.hit_stamp++;
					}
					result.styles.release(result.pseudo_styles[*existing].style_index);
					result.pseudo_styles.write[*existing].style_index = -1;
					diff |= STYLE_DIFF_LAYOUT_BOXES | STYLE_DIFF_PAINT;
				}
			}
		}
	}

	void record_element_share() {
		if (fp_active && !took_share && (*I.cascade_ptr).tree_counts == 0) { // (a style that reads where its element stands is not the one the other elements of its fingerprint have)
			I.trim_element_shares(result.styles, dom.size());
			StyleEngine::Impl::ElementShare &es = I.element_shares[element_key];
			es.stamp = ++I.share_tick;
			es.share_key = share_key;
			es.root_font_size = I.root_font_size;
			es.parent_kw = (uint8_t)parent_kw;
			es.sibling_dependent = css_selector_sibling_combinator_steps() != sibling_steps_before;
		}
	}

	void mark_dirty_from_diff() {
		if (diff & STYLE_DIFF_LAYOUT) {
			dom.mark_layout_dirty(child, !(diff & STYLE_DIFF_LAYOUT_SHAPE));
		} else if (diff & STYLE_DIFF_CONTAINING) {
			dom.mark_containing_dirty(child);
		} else if (diff & STYLE_DIFF_PAINT) {
			dom.mark_dirty(child, DIRTY_PAINT);
		}
		if (diff & STYLE_DIFF_MOVED) {
			dom.mark_transform_moved(child);
		}
		changed = diff != 0;
		any_change = any_change || changed;
	}

	void release_previous_style() {
		if (!I.prev_index.is_empty()) {
			// The style this element had before the full restyle is done with: nothing reads it after its own transition comparison. The
			// slot goes when the last element on it has been here, so the old pool shrinks as the new one fills (the peak is about one pool
			// and not two). Nothing outside this update() reads the old styles: the boxes are made again after a full restyle.
			I.sharing_stats.peak_styles = MAX(I.sharing_stats.peak_styles, (uint32_t)(result.styles.live_count() + I.prev_pool.live_count()));
			if (child < I.prev_index.size() && I.prev_index[child] >= 0) {
				if (I.prev_pool.has_slot(I.prev_index[child])) {
					I.prev_pool.release(I.prev_index[child]);
					I.prev_pool.end_frame();
				}
				I.prev_index[child] = -1;
			}
		}
	}

	void note_hit_special() {
		{
			const int32_t now_slot = dom.get(child).style_index;
			if (old_hit_special != (result.styles.has_slot(now_slot) && result.styles[now_slot].hit_special())) {
				I.hit_stamp++;
			}
		}
	}

	// What this element reads goes to the elements above it.
	void note_element_customs_reads() {
		if (track_customs) {
			// What this element reads goes to the elements above it (CUSTOMS_ANY for what a changed property can reach without a var(): a
			// declared custom property, a pseudo-element's style, a custom property animating).
			const int32_t reads_slot = dom.get(child).style_index;
			uint16_t reads = result.styles.has_slot(reads_slot) ? result.styles.entry(reads_slot).uses_customs : uint16_t(CUSTOMS_ANY);
			if (has_pseudo_styles(child)) {
				reads |= CUSTOMS_ANY;
			}
			if (element_animates_customs(I.anims.getptr(child))) {
				reads |= CUSTOMS_ANY;
			}
			note_customs_reads(child, reads | customs_bloom_of(child));
		}
	}

	// Hidden subtrees are cleared and not walked; the others get a frame when something below has to be looked at.
	void visit_children() {
		Node &cn2 = dom.get_mut(child);
		const bool hidden = I.skip_hidden_subtrees && result.styles.has_slot(slot) && result.styles[slot].display == DISPLAY_NONE;
		const bool subtree = parent_subtree || (dirty_bits & DIRTY_SUBTREE_STYLE) || container_restyle;
		const bool children_changed = (dirty_bits & DIRTY_CHILDREN_CHANGED) != 0;
		const bool structural_here = cn2.style_structural || children_changed || !was_styled || parent_siblings_changed; // its place among its siblings may be another
		cn2.dirty &= ~STYLE_BITS;
		cn2.style_structural = false;
		if (hidden) {
			if (cn2.first_child != INVALID_NODE) {
				if (was_styled && old_display != DISPLAY_NONE) {
					I.clear_hidden_subtree(dom, result, child, false);
				} else if (full && (!I.anims.is_empty() || !I.containers.is_empty() || !I.styled_once.is_empty())) {
					I.clear_hidden_subtree(dom, result, child, false);
				} else if ((dirty_bits & (DIRTY_CHILD_STYLE | DIRTY_CHILDREN_CHANGED)) != 0) {
					I.clear_hidden_subtree(dom, result, child, true);
				}
			}
			return;
		}
		if (skip_subtree && cn2.first_child != INVALID_NODE) {
			I.custom_subtrees_skipped++;
		}
		bool descend = !skip_subtree && cn2.first_child != INVALID_NODE && (need || child_dirty || parent_force || subtree || root_overflow_flip);
		if (descend) {
			// A selector that reads the structure on an ancestor (`li:first-child a`) reads what only a change of position can alter: the
			// elements below one whose place among its siblings may have changed are looked at again, and not those below one restyled for
			// another reason (a class, a state, a style written).
			const bool position_forces = need && I.has_structural_nonsubject && (parent_pos_changed || structural_here);
			bool force_children = subtree || (need && inherits_changed) || position_forces || (I.has_structural_from_end && children_changed) || root_overflow_flip;
			// Children of a node forced only for its custom properties keep that reason when nothing else forces them.
			const bool children_customs_only = customs_only && !subtree && !position_forces && !(I.has_structural_from_end && children_changed);
			I.filter.add(hash_tag(cn2.tag));
			if (cn2.id != StringName()) {
				I.filter.add(hash_id(I.quirk_name(cn2.id)));
			}
			for (const StringName &c : cn2.classes) {
				I.filter.add(hash_class(I.quirk_name(c)));
			}
			stack.push_back({ child, cn2.first_child, slot, force_children, true, subtree, children_customs_only, have_fp ? child_fp : 0u, have_fp || !fp_enabled, position_forces, I.has_structural_from_end && children_changed, children_customs_only ? customs_bloom : uint16_t(0) });
		}
	}

	// ---- After the walk ----

	bool finish() {
		if (any_change) {
			I.style_serial++;
			I.computed_stamp++;
		}
		I.prev_pool.clear();
		I.prev_index.clear();
		I.customs_moves.clear(); // (the copies it holds the maps of are let go of with them)
		dom.note_dirty_cleared();
		return any_change;
	}
};

} // namespace

bool StyleEngine::update(Dom &p_dom, StyleResult &r_result, bool p_full) {
	Impl &I = *impl;
	RestyleScratch restyle_scratch;
	Impl::CascadeLease cascade_lease(I);
	StyleUpdate up(I, p_dom, r_result, restyle_scratch);
	up.forget_dead();
	ViewportReadWatch<Impl> viewport_watch(I);
	up.prepare_index();
	CssSelectorPass selector_pass(p_dom); // what a :has(~ .x) finds out about a row is kept for the rows after it
	up.attach_result(this);
	up.decide_full(p_full);
	up.release_dead_styles();
	up.drop_pending_donors();
	up.begin_full_restyle();
	up.forget_stale_fingerprints();
	up.check_link_colors();
	up.restyle_for_viewport();
	if (!up.patch_inline_only()) {
		up.start_walk();
		up.walk();
	}
	if (restyle_scratch.computed) {
		I.whole_style_updates++;
	}
	return up.finish();
}

bool StyleEngine::has_font_metric_readers() const {
	return impl->font_readers_seen;
}

void StyleEngine::note_fonts_changed() {
	impl->forget_shared_styles();
	impl->element_shares.clear();
}

uint32_t StyleEngine::get_computed_stamp() const {
	return impl->computed_stamp;
}

uint32_t StyleEngine::get_hit_stamp() const {
	return impl->hit_stamp;
}

uint32_t StyleEngine::get_style_serial() const {
	return impl->style_serial;
}

bool StyleEngine::has_pseudo_rules_for(PseudoElement p_pseudo) {
	impl->ensure_index();
	return impl->has_pseudo_rules[p_pseudo];
}

bool StyleEngine::compute_part_style(Dom &p_dom, const StyleResult &p_result, NodeId p_node, PseudoElement p_pseudo, uint32_t p_state, ComputedStyle &r_style) {
	Impl &I = *impl;
	Impl::CascadeLease cascade_lease(I);
	I.ensure_index();
	if (!I.has_pseudo_rules[p_pseudo] || !p_dom.is_alive(p_node)) {
		return false;
	}
	const ComputedStyle *parent_style = nullptr;
	int parent_kw = 3;
	ComputedStyle *owned_parent = nullptr;
	const int32_t slot = p_dom.get(p_node).style_index;
	if (p_result.styles.has_slot(slot)) {
		parent_style = &p_result.styles[slot];
		parent_kw = p_result.styles.entry(slot).keyword;
	} else {
		owned_parent = memnew(ComputedStyle);
		if (!compute_on_demand(p_dom, p_result, p_node, *owned_parent, PSEUDO_ELEMENT_NONE, &parent_kw)) {
			memdelete(owned_parent);
			return false;
		}
		parent_style = owned_parent;
	}
	(*I.cascade_ptr).clear();
	css_set_scrollbar_match_state(p_state);
	I.collect_matches(p_dom, p_node, p_pseudo, nullptr, (*I.cascade_ptr));
	css_set_scrollbar_match_state(0);
	if ((*I.cascade_ptr).touched.is_empty()) {
		if (owned_parent) {
			memdelete(owned_parent);
		}
		return false;
	}
	int kw = 0;
	I.compute_style(p_dom, p_node, parent_style, parent_kw, p_pseudo, (*I.cascade_ptr), r_style, kw);
	if (owned_parent) {
		memdelete(owned_parent);
	}
	return true;
}

void StyleEngine::set_skip_hidden_subtrees_for_test(bool p_skip) {
	if (impl->skip_hidden_subtrees == p_skip) {
		return;
	}
	impl->skip_hidden_subtrees = p_skip;
	impl->force_full = true;
}

bool StyleEngine::is_skip_hidden_subtrees_enabled() const {
	return impl->skip_hidden_subtrees;
}

// ---- Script-set inline style ----

// r_last_value: where the value of the last declaration starts.
static String _declarations_to_text(const Vector<CssDeclaration> &p_decls, int *r_last_value = nullptr) {
	css_work_add(g_css_work.declaration_texts);
	String s;
	for (const CssDeclaration &d : p_decls) {
		if (!s.is_empty()) {
			s += " ";
		}
		s += String(d.name);
		s += ": ";
		if (r_last_value) {
			*r_last_value = s.length();
		}
		s += css_serialize_tokens(d.value) + (d.important ? " !important;" : ";");
	}
	return s;
}

// Two values as a script wrote them, token by token (where in the source they were is no part of what they say).
static bool inline_tokens_equal(const CssTokenList &p_a, const CssTokenList &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (int i = 0; i < p_a.size(); i++) {
		const CssToken &a = p_a[i], &b = p_b[i];
		if (a.type != b.type || a.number != b.number || a.number_is_integer != b.number_is_integer || a.hash_is_id != b.hash_is_id || a.value != b.value) {
			return false;
		}
	}
	return true;
}

// A bar's width, a marker's position: the value written last frame with another number in it. When the property is the last declaration
// of the attribute and takes any number from 0 up in that unit, there is nothing to check or to expand again: the number goes where the old
// one is. False: not such a write, and nothing was touched.
bool StyleEngine::Impl::write_number_in_place(InlineEntry &r_entry, const String &p_attribute, const StringName &p_property, const String &p_value, bool &r_changed) {
	const int last = r_entry.declarations.size() - 1;
	if (last < 0 || r_entry.declarations[last].name != p_property || r_entry.declarations[last].important || r_entry.declarations[last].value.size() != 1 || r_entry.set.origin != ORIGIN_INLINE || p_value.is_empty() || !is_digit(p_value[0]) || r_entry.source != p_attribute) {
		return false;
	}
	const CssProp prop = css_property_from_name(p_property);
	const CssToken &old = r_entry.declarations[last].value[0];
	if (!css_is_patchable(prop, &old, 1) || prop == CSS_PROP_TRANSFORM || (old.type == CSS_TOKEN_NUMBER && prop != CSS_PROP_OPACITY && prop != CSS_PROP_FLEX_GROW)) {
		return false; // (a length without a unit is valid as 0 alone)
	}
	for (int i = 0; i < last; i++) {
		if (r_entry.declarations[i].name == p_property) {
			return false;
		}
	}
	ExpandedDecl *expanded = nullptr;
	for (ExpandedDecl &x : r_entry.set.decls) {
		if (x.decl_index == last) {
			if (expanded || x.prop != prop) {
				return false;
			}
			expanded = &x;
		}
	}
	CssTokenList toks;
	css_tokenize(p_value, toks);
	while (!toks.is_empty() && toks[toks.size() - 1].type == CSS_TOKEN_EOF) {
		toks.resize(toks.size() - 1);
	}
	if (!expanded || toks.size() != 1 || toks[0].type != old.type || (old.type == CSS_TOKEN_DIMENSION && toks[0].value != old.value) || !Math::is_finite(toks[0].number)) {
		return false;
	}
	r_changed = !inline_tokens_equal(r_entry.declarations[last].value, toks);
	if (r_changed) {
		expanded->value = toks;
		r_entry.declarations.write[last].value = toks;
		if (r_entry.made_value > 0 && r_entry.made.ptr() == r_entry.source.ptr()) {
			// Only the number at the end is another (a bar that fills, frame after frame).
			r_entry.source = r_entry.source.left(r_entry.made_value) + (css_serialize_tokens(toks) + ";");
		} else {
			r_entry.source = _declarations_to_text(r_entry.declarations, &r_entry.made_value);
		}
		r_entry.made = r_entry.source;
		r_changed = r_entry.source != p_attribute; // (digits past what the attribute keeps)
	}
	return true;
}

bool StyleEngine::set_inline_property(Dom &p_dom, NodeId p_node, const StringName &p_property, const String &p_value, bool *r_invalid) {
	if (!p_dom.is_alive(p_node) || p_dom.get(p_node).type != NODE_ELEMENT) {
		return false;
	}
	Impl &I = *impl;
	bool only_inline = false;
	I.begin_inline_write(p_dom, p_node, only_inline);
	const String *cur = p_dom.get_attribute(p_node, SNAME("style"));
	if (Impl::InlineEntry *e = cur ? I.inline_cache.getptr(p_node) : nullptr) {
		bool changed = false;
		if (Impl::write_number_in_place(*e, *cur, p_property, p_value, changed)) {
			if (changed) {
				p_dom.set_attribute(p_node, SNAME("style"), e->source);
				p_dom.mark_dirty(p_node, DIRTY_STYLE);
				I.end_inline_write(p_dom, p_node, only_inline, e->declarations[e->declarations.size() - 1]);
			}
			return changed;
		}
	}
	String name = p_property;
	if (!name.begins_with("--")) {
		name = name.to_lower();
	}
	Vector<CssDeclaration> decls;
	// The cache holds what parsing the attribute gives while it still says the same text: the declarations a script wrote last frame
	// are neither parsed nor expanded again.
	bool cache_matches = false;
	if (cur) {
		const Impl::InlineEntry *cached = I.inline_cache.getptr(p_node);
		if (cached && cached->source == *cur && cached->set.origin == ORIGIN_INLINE) {
			decls = cached->declarations;
			cache_matches = true;
		} else {
			css_parse_declaration_list(*cur, decls);
		}
	}
	CssDeclaration nd;
	bool add = false;
	if (!p_value.strip_edges().is_empty()) {
		CssTokenList toks;
		css_tokenize(p_value, toks);
		while (!toks.is_empty() && (toks[toks.size() - 1].type == CSS_TOKEN_EOF || toks[toks.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
			toks.remove_at(toks.size() - 1);
		}
		while (!toks.is_empty() && toks[0].type == CSS_TOKEN_WHITESPACE) {
			toks.remove_at(0);
		}
		// Trailing "!important".
		bool important = false;
		int n = toks.size();
		if (n >= 2 && toks[n - 1].type == CSS_TOKEN_IDENT && css_ascii_eq(toks[n - 1].value, "important")) {
			int j = n - 2;
			while (j >= 0 && toks[j].type == CSS_TOKEN_WHITESPACE) {
				j--;
			}
			if (j >= 0 && toks[j].type == CSS_TOKEN_DELIM && toks[j].value == "!") {
				toks.resize(j);
				while (!toks.is_empty() && toks[toks.size() - 1].type == CSS_TOKEN_WHITESPACE) {
					toks.remove_at(toks.size() - 1);
				}
				important = true;
			}
		}
		// The value the declaration already has, written last and once: nothing changes, so nothing is marked (a script that writes the
		// same width every frame costs the comparison alone, and the page is not restyled).
		{
			int matches = 0, last_match = -1;
			for (int i = 0; i < decls.size(); i++) {
				if (String(decls[i].name) == name) {
					matches++;
					last_match = i;
				}
			}
			if (matches == 1 && last_match == decls.size() - 1 && decls[last_match].important == important && inline_tokens_equal(decls[last_match].value, toks)) {
				return false;
			}
		}
		if (!css_declaration_is_valid(StringName(name), toks)) {
			if (r_invalid) {
				*r_invalid = true; // the caller says so (HtmlElement::set_style()); the page is left as it was
			}
			return false; // Invalid values are ignored, like CSSStyleDeclaration.setProperty.
		}
		nd.name = StringName(name);
		nd.value = toks;
		nd.important = important;
		add = true;
	}
	if (!add) {
		bool present = false;
		for (const CssDeclaration &d : decls) {
			present = present || String(d.name) == name;
		}
		if (!present) {
			return false; // Taking back what was never set.
		}
	}
	// Without the declarations of this name (all of them: the last one wins, so an earlier one is only dead text), then the new one.
	const int old_count = decls.size();
	Vector<int> new_index; // where each old declaration went, -1 for one dropped
	new_index.resize(old_count);
	Vector<CssDeclaration> kept;
	for (int i = 0; i < old_count; i++) {
		if (String(decls[i].name) == name) {
			new_index.write[i] = -1;
		} else {
			new_index.write[i] = kept.size();
			kept.push_back(decls[i]);
		}
	}
	if (add) {
		kept.push_back(nd);
	}
	decls = kept;
	if (decls.is_empty()) {
		if (cur) {
			p_dom.remove_attribute(p_node, SNAME("style"));
		}
		I.inline_cache.erase(p_node);
	} else {
		const String text = _declarations_to_text(decls);
		if (cur && *cur == text) {
			return false; // The same declarations in the same order: the attribute and the cache already say it.
		}
		if (cache_matches) {
			// The entry for the new text is made here from what is in hand, so the next style update does not serialise-and-parse it
			// again (get_inline_set() finds the text unchanged and keeps this): the expanded declarations of the ones kept are renumbered,
			// and only the new one is expanded (css_declaration_is_valid() has been through it above).
			Impl::InlineEntry &e = I.inline_cache[p_node];
			LocalVector<ExpandedDecl> expanded;
			for (const ExpandedDecl &x : e.set.decls) {
				const int ni = x.decl_index >= 0 && x.decl_index < old_count ? new_index[x.decl_index] : -1;
				if (ni >= 0) {
					expanded.push_back(x);
					expanded[expanded.size() - 1].decl_index = ni;
				}
			}
			if (add) {
				I.expand_declaration(nd, decls.size() - 1, &I.base_path, expanded, true);
			}
			e.source = text;
			e.declarations = decls;
			e.set.decls = expanded;
		} else {
			I.inline_cache.erase(p_node); // made by the next update, from the attribute
		}
		p_dom.set_attribute(p_node, SNAME("style"), text);
	}
	p_dom.mark_dirty(p_node, DIRTY_STYLE);
	if (add) {
		I.end_inline_write(p_dom, p_node, only_inline, nd);
	}
	return true;
}

void StyleEngine::set_inline_number(Dom &p_dom, NodeId p_node, const StringName &p_property, const String &p_number) {
	if (!p_dom.is_alive(p_node) || p_dom.get(p_node).type != NODE_ELEMENT) {
		return;
	}
	Impl &I = *impl;
	const String text = String(p_property) + ":" + p_number;
	bool only_inline = false;
	I.begin_inline_write(p_dom, p_node, only_inline);
	Impl::InlineEntry *e = I.inline_cache.getptr(p_node);
	const String *cur = p_dom.get_attribute(p_node, SNAME("style"));
	if (!cur || !e || e->set.origin != ORIGIN_INLINE || e->source != *cur || e->declarations.size() != 1 || e->declarations[0].name != p_property || e->declarations[0].value.size() != 1 || e->declarations[0].value[0].type != CSS_TOKEN_NUMBER || e->set.decls.size() != 1 || e->set.decls[0].value.size() != 1) {
		p_dom.set_attribute(p_node, SNAME("style"), text); // the next update parses it
		return;
	}
	CssDeclaration &d = e->declarations.write[0];
	CssToken &number = d.value.write[0];
	number.value = p_number;
	number.number = p_number.to_float(); // (what parsing the attribute gives)
	number.number_is_integer = !p_number.contains_char('.');
	e->set.decls[0].value = d.value;
	e->source = text;
	p_dom.set_attribute(p_node, SNAME("style"), text);
	I.end_inline_write(p_dom, p_node, only_inline, d);
}

// ---- Typed writes (task 690) ----

// Whether the entry is what the node's style attribute says: its text has not been made yet (a typed write), or it is the text of the entry.
bool StyleEngine::Impl::inline_entry_current(const Dom &p_dom, NodeId p_node, const InlineEntry &p_entry) const {
	if (p_dom.is_style_text_lazy(p_node)) {
		return true;
	}
	const String *cur = p_dom.get_attribute(p_node, SNAME("style"));
	return cur && p_entry.source == *cur;
}

String StyleEngine::Impl::style_text_for(NodeId p_node) {
	const InlineEntry *e = inline_cache.getptr(p_node);
	ERR_FAIL_NULL_V(e, String());
	InlineEntry &entry = inline_cache[p_node];
	entry.source = _declarations_to_text(entry.declarations); // (what the next reader of the cache compares the attribute with)
	return entry.source;
}

void StyleEngine::Impl::dom_gone(Dom *p_dom) {
	if (lazy_dom == p_dom) {
		lazy_dom = nullptr;
	}
}

void StyleEngine::Impl::flush_lazy_style_text() {
	if (!lazy_dom) {
		return;
	}
	LocalVector<NodeId> nodes;
	for (const KeyValue<NodeId, InlineEntry> &kv : inline_cache) {
		if (lazy_dom->is_style_text_lazy(kv.key)) {
			nodes.push_back(kv.key);
		}
	}
	for (const NodeId n : nodes) {
		lazy_dom->materialize_style_text(n);
	}
}

void StyleEngine::Impl::release_lazy_dom() {
	if (lazy_dom) {
		flush_lazy_style_text();
		lazy_dom->set_style_text_provider(nullptr);
		lazy_dom = nullptr;
	}
}

// Whether the declaration the typed write targets has the tokens a value of that kind is written with.
static bool typed_shape_fits(StyleEngine::InlineTypedValue::Kind p_kind, const CssTokenList &p_tokens) {
	typedef StyleEngine::InlineTypedValue V;
	const CssToken *t = p_tokens.ptr();
	switch (p_kind) {
		case V::NUMBER:
			return p_tokens.size() == 1 && t[0].type == CSS_TOKEN_NUMBER;
		case V::LENGTH_PX:
			return p_tokens.size() == 1 && t[0].type == CSS_TOKEN_DIMENSION && t[0].value == "px";
		case V::ANGLE_DEG:
			return p_tokens.size() == 1 && t[0].type == CSS_TOKEN_DIMENSION && t[0].value == "deg";
		case V::PAIR_PX:
			return p_tokens.size() == 3 && t[0].type == CSS_TOKEN_DIMENSION && t[0].value == "px" && t[1].type == CSS_TOKEN_WHITESPACE && t[2].type == CSS_TOKEN_DIMENSION && t[2].value == "px";
		case V::PAIR_NUMBER:
			return p_tokens.size() == 3 && t[0].type == CSS_TOKEN_NUMBER && t[1].type == CSS_TOKEN_WHITESPACE && t[2].type == CSS_TOKEN_NUMBER;
		case V::COLOR:
			return p_tokens.size() == 12 && t[0].type == CSS_TOKEN_FUNCTION && t[0].value == "rgba" && t[1].type == CSS_TOKEN_NUMBER && t[2].type == CSS_TOKEN_COMMA && t[3].type == CSS_TOKEN_WHITESPACE && t[4].type == CSS_TOKEN_NUMBER && t[5].type == CSS_TOKEN_COMMA && t[6].type == CSS_TOKEN_WHITESPACE && t[7].type == CSS_TOKEN_NUMBER && t[8].type == CSS_TOKEN_COMMA && t[9].type == CSS_TOKEN_WHITESPACE && t[10].type == CSS_TOKEN_NUMBER && t[11].type == CSS_TOKEN_CLOSE_PAREN;
	}
	return false;
}

// The tokens of a kind that carry a number, and how many numbers it has.
static int typed_slots(StyleEngine::InlineTypedValue::Kind p_kind, int *r_index) {
	typedef StyleEngine::InlineTypedValue V;
	switch (p_kind) {
		case V::NUMBER:
		case V::LENGTH_PX:
		case V::ANGLE_DEG:
			r_index[0] = 0;
			return 1;
		case V::PAIR_PX:
		case V::PAIR_NUMBER:
			r_index[0] = 0;
			r_index[1] = 2;
			return 2;
		case V::COLOR:
			r_index[0] = 1;
			r_index[1] = 4;
			r_index[2] = 7;
			r_index[3] = 10;
			return 4;
	}
	return 0;
}

bool StyleEngine::set_inline_typed(Dom &p_dom, NodeId p_node, const StringName &p_property, const InlineTypedValue &p_value, bool &r_handled) {
	r_handled = false;
	if (!p_dom.is_alive(p_node) || p_dom.get(p_node).type != NODE_ELEMENT) {
		return false;
	}
	Impl &I = *impl;
	Impl::InlineEntry *e = I.inline_cache.getptr(p_node);
	if (!e || e->set.origin != ORIGIN_INLINE || (I.lazy_dom && I.lazy_dom != &p_dom) || !I.inline_entry_current(p_dom, p_node, *e)) {
		return false; // no entry yet: the first write is a text one, which makes it
	}
	// The one declaration of the property, not important, with the shape this kind of value has.
	int target = -1;
	for (int i = 0; i < e->declarations.size(); i++) {
		if (e->declarations[i].name == p_property) {
			if (target >= 0) {
				return false; // a dead earlier one: the text path drops it
			}
			target = i;
		}
	}
	if (target < 0 || e->declarations[target].important || !typed_shape_fits(p_value.kind, e->declarations[target].value)) {
		return false;
	}
	int index[4] = { 0, 0, 0, 0 };
	const int slots = typed_slots(p_value.kind, index);
	double number[4] = { 0.0, 0.0, 0.0, 0.0 };
	bool integer[4] = { false, false, false, false };
	for (int i = 0; i < slots; i++) {
		if (!css_round_number(p_value.v[i], number[i], integer[i])) {
			return false; // NaN, infinity: the text path says what they are
		}
	}
	// The expanded declaration is the same tokens under the property's own name (a shorthand, or a value with var(), is not).
	ExpandedDecl *expanded = nullptr;
	const bool custom = String(p_property).begins_with("--");
	const CssProp prop = custom ? CSS_PROP_CUSTOM : css_property_from_name(p_property);
	if (prop == CSS_PROP_INVALID || (!custom && (css_is_shorthand(prop) || prop >= CSS_PROP_LONGHAND_COUNT))) {
		return false;
	}
	for (ExpandedDecl &x : e->set.decls) {
		if (x.decl_index == target) {
			if (expanded || x.prop != prop || x.has_var || x.revert_layer || (custom && x.custom != p_property)) {
				return false;
			}
			expanded = &x;
		}
	}
	if (!expanded) {
		return false;
	}
	const int last = e->declarations.size() - 1;
	const bool moves = target != last;
	if (moves) {
		// The text path puts the property last. Where nothing after it reaches the same property that is only the order of the text, and
		// it is kept; where something does (a shorthand, a logical alias), the text path decides.
		const CssProp physical = custom ? CSS_PROP_CUSTOM : css_logical_to_physical(prop, false, 0);
		for (const ExpandedDecl &x : e->set.decls) {
			if (&x == expanded) {
				continue;
			}
			if (x.has_var && x.prop != CSS_PROP_CUSTOM) {
				return false;
			}
			if (custom ? (x.prop == CSS_PROP_CUSTOM && x.custom == p_property) : (x.prop != CSS_PROP_CUSTOM && (x.prop == prop || css_logical_to_physical((CssProp)x.prop, false, 0) == physical || css_is_shorthand((CssProp)x.prop)))) {
				return false;
			}
		}
	}
	// Does it say what the declaration says? (A number written out by the tokenizer keeps its text: it is the same value when the text is.)
	bool same = !moves;
	{
		const CssTokenList &tokens = e->declarations[target].value;
		for (int i = 0; i < slots && same; i++) {
			const CssToken &t = tokens[index[i]];
			same = t.number == number[i] && t.number_is_integer == integer[i] && (t.value.is_empty() || t.type == CSS_TOKEN_DIMENSION || t.value == css_format_number(number[i]));
		}
	}
	if (same) {
		r_handled = true;
		return false;
	}
	bool only_inline = false;
	I.begin_inline_write(p_dom, p_node, only_inline);
	// Written into the tokens. The expanded declaration shares them with the entry's: it lets go first, so the write is in place when nothing
	// else holds them (a computed custom property does, and then it is copied, as any shared value is).
	expanded->value = CssTokenList();
	CssDeclaration &decl = e->declarations.write[target];
	CssToken *tokens = decl.value.ptrw();
	for (int i = 0; i < slots; i++) {
		CssToken &t = tokens[index[i]];
		t.number = number[i];
		t.number_is_integer = integer[i];
		if (t.type != CSS_TOKEN_DIMENSION) {
			t.value = String(); // (written out from the number when the text is made)
		}
	}
	expanded->value = decl.value;
	if (moves) {
		// The declaration goes last, as the text path puts it, and the others' places in the list move up one.
		CssDeclaration moved = e->declarations[target];
		for (int i = target; i < last; i++) {
			e->declarations.write[i] = e->declarations[i + 1];
		}
		e->declarations.write[last] = moved;
		for (ExpandedDecl &x : e->set.decls) {
			if (x.decl_index == target) {
				x.decl_index = last;
				x.seq = I.next_seq++;
			} else if (x.decl_index > target) {
				x.decl_index--;
			}
		}
	}
	if (!I.lazy_dom) {
		I.lazy_dom = &p_dom;
		p_dom.set_style_text_provider(&I);
	}
	p_dom.note_style_text_written(p_node);
	I.end_inline_write(p_dom, p_node, only_inline, e->declarations[last]);
	r_handled = true;
	return true;
}

// An inline value a script writes can go straight into the element's style when that is all that changed: nothing the element matches
// changed, no declaration beats an inline one, and the property is a field of its own. The writes of a frame are listed
// (InlineEntry::patched), the node says they are all there is (Node::style_inline_only: any other mark for the style takes that back),
// and update() writes the fields (patch_inline()) in place of matching and computing the element again.
void StyleEngine::Impl::begin_inline_write(const Dom &p_dom, NodeId p_node, bool &r_only) {
	const Node &n = p_dom.get(p_node);
	r_only = !(n.dirty & DIRTY_STYLE) || n.style_inline_only;
	if (!(n.dirty & DIRTY_STYLE)) {
		if (InlineEntry *e = inline_cache.getptr(p_node)) {
			e->patched.clear(); // left by an update that ran the cascade
		}
	}
}

void StyleEngine::Impl::end_inline_write(Dom &p_dom, NodeId p_node, bool p_only, const CssDeclaration &p_decl) {
	if (!p_only || !index_valid || p_decl.important) {
		return;
	}
	InlineEntry *e = inline_cache.getptr(p_node);
	const CssProp prop = css_property_from_name(p_decl.name);
	if (!e || !inline_entry_current(p_dom, p_node, *e) || prop >= CSS_PROP_LONGHAND_COUNT || ((important_props[prop] || important_logical) && !e->won.has(prop)) || !css_is_patchable(prop, p_decl.value.ptr(), p_decl.value.size())) {
		return;
	}
	for (const CssDeclaration &d : e->declarations) {
		if (d.important) {
			return;
		}
	}
	if (!e->patched.has(prop)) {
		e->patched.push_back(prop);
	}
	p_dom.get_mut(p_node).style_inline_only = true;
}

bool StyleEngine::Impl::patch_inline(Dom &p_dom, NodeId p_node, const ComputedStyle *p_parent, StyleResult &r_result, uint8_t &r_diff) {
	InlineEntry *e = inline_cache.getptr(p_node);
	if (!e || e->patched.is_empty() || !inline_entry_current(p_dom, p_node, *e) || (p_dom.has_mod_boxes && confined_picker_box(p_dom, p_node) != INVALID_NODE) || has_inherit_keyword || has_attr_function || env.forced_colors || tix().inv_attr.has(SNAME("style")) || anims.getptr(p_node)) {
		return false;
	}
	{
		const ComputedStyle &s = r_result.styles[p_dom.get(p_node).style_index];
		if (!s.transitions.is_empty() || !s.animations.is_empty() || s.uses_anchor_functions || s.display == DISPLAY_NONE) {
			return false;
		}
	}
	ComputedStyle *s = r_result.writable(p_dom, p_node);
	StyleContext ctx = make_context(*s, p_parent, &p_dom, p_node);
	for (const uint16_t prop : e->patched) {
		const ExpandedDecl *decl = nullptr;
		for (const ExpandedDecl &d : e->set.decls) {
			if (d.prop == prop) {
				decl = &d;
			}
		}
		if (!decl || !css_is_patchable((CssProp)prop, decl->value.ptr(), decl->value.size()) || !css_patch_property((CssProp)prop, decl->value.ptr(), decl->value.size(), ctx, r_diff)) {
			return false; // (the cascade that follows compares with what is already written: the caller keeps r_diff)
		}
	}
	patched_width_only = e->patched.size() == 1 && e->patched[0] == CSS_PROP_WIDTH;
	patched_grow_only = e->patched.size() == 1 && e->patched[0] == CSS_PROP_FLEX_GROW;
	patched_moved_only = true;
	for (const uint16_t prop : e->patched) {
		patched_moved_only = patched_moved_only && prop == CSS_PROP_TRANSFORM;
	}
	e->patched.clear();
	r_result.note_style(*s);
	r_result.styles.klass(p_dom.get(p_node).style_index) = next_style_class++;
	return true;
}

String StyleEngine::get_inline_property(const Dom &p_dom, NodeId p_node, const StringName &p_property) const {
	if (!p_dom.is_alive(p_node)) {
		return String();
	}
	const String *cur = p_dom.get_attribute(p_node, SNAME("style"));
	if (!cur) {
		return String();
	}
	String name = p_property;
	if (!name.begins_with("--")) {
		name = name.to_lower();
	}
	Vector<CssDeclaration> decls;
	css_parse_declaration_list(*cur, decls);
	for (int i = decls.size() - 1; i >= 0; i--) {
		if (String(decls[i].name) == name) {
			// A colour property's color-mix() reads back normalised, as Chrome's CSSOM has it; a custom property keeps what was written.
			String text = name.begins_with("--") ? String() : css_serialize_color_mix(decls[i].value.ptr(), decls[i].value.size(), false);
			if (text.is_empty()) {
				text = css_serialize_tokens(decls[i].value);
			}
			return text + (decls[i].important ? " !important" : "");
		}
	}
	return String();
}

String StyleEngine::get_property_value_text(const ComputedStyle &p_style, const StringName &p_property) {
	String name = p_property;
	if (name.begins_with("--")) {
		if (p_style.custom_properties.is_null()) {
			return String();
		}
		const CssTokenList *v = p_style.custom_properties->get(p_property);
		return v ? css_serialize_tokens(*v) : String();
	}
	CssProp p = css_property_from_name(StringName(name.to_lower()));
	if (p == CSS_PROP_INVALID) {
		return String();
	}
	return css_serialize_property(p, p_style);
}

// The style whose map of custom properties is the right one for an element (task 771): an update that left out the elements below one, none of
// which read what changed, did not give them the map it made. An element that declares no custom property has its parent's, so the nearest one
// above (or the top) that does has it. p_style is the element's own style, which is the answer unless such an update has run.
const ComputedStyle *StyleEngine::Impl::customs_authority(const Dom &p_dom, const StyleResult &p_result, NodeId p_node, const ComputedStyle *p_style) const {
	if (custom_subtrees_skipped == 0 || !customs_subtree_valid || !registered.is_empty()) {
		return p_style;
	}
	const ComputedStyle *s = p_style;
	NodeId n = p_node;
	while (true) {
		const int32_t slot = p_dom.get(n).style_index;
		if (slot < 0 || !p_result.styles.has_slot(slot)) {
			break;
		}
		s = &p_result.styles[slot];
		const NodeId parent = p_dom.get(n).parent;
		if ((p_result.styles.entry(slot).uses_customs & CUSTOMS_ANY) || element_animates_customs(anims.getptr(n)) || parent == INVALID_NODE || parent == p_dom.get_document() || p_dom.get(parent).type != NODE_ELEMENT || p_dom.get(parent).style_index < 0) {
			break;
		}
		n = parent;
	}
	return s;
}

bool StyleEngine::compute_on_demand(const Dom &p_dom, const StyleResult &p_result, NodeId p_node, ComputedStyle &r_style, PseudoElement p_pseudo, int *r_font_keyword) const {
	if (p_node == INVALID_NODE || !p_dom.is_alive(p_node)) {
		return false;
	}
	if (p_dom.get(p_node).type == NODE_TEXT) {
		if (p_pseudo != PSEUDO_ELEMENT_NONE) {
			return false;
		}
		p_node = p_dom.get(p_node).parent;
		if (p_node == INVALID_NODE || !p_dom.is_alive(p_node)) {
			return false;
		}
	}
	if (p_dom.get(p_node).type != NODE_ELEMENT) {
		return false;
	}
	Impl &I = *impl;
	I.ensure_index();
	if (p_pseudo == PSEUDO_ELEMENT_NONE) {
		const int32_t slot = p_dom.get(p_node).style_index;
		if (p_result.styles.has_slot(slot)) {
			r_style = p_result.styles[slot];
			if (r_font_keyword) {
				*r_font_keyword = p_result.styles.entry(slot).keyword;
			}
			return true;
		}
	} else {
		if (!I.has_pseudo_rules[p_pseudo]) {
			return false;
		}
		if (p_pseudo == PSEUDO_ELEMENT_BACKDROP && !(p_dom.get(p_node).state & STATE_TOP_LAYER)) {
			return false;
		}
		const uint64_t key = (uint64_t(p_node) << 8) | uint64_t(p_pseudo);
		if (const int32_t *idx = p_result.pseudo_index.getptr(key)) {
			const int32_t ps_slot = p_result.pseudo_styles[*idx].style_index;
			if (p_result.styles.has_slot(ps_slot)) {
				r_style = p_result.styles[ps_slot];
				if (r_font_keyword) {
					*r_font_keyword = p_result.styles.entry(ps_slot).keyword;
				}
				return true;
			}
		}
	}

	// Walk up to the nearest styled ancestor (or the root) so inheritance, custom properties and font-size keywords match update().
	LocalVector<NodeId> chain;
	NodeId styled_ancestor = INVALID_NODE;
	for (NodeId cur = p_node; cur != INVALID_NODE && p_dom.is_alive(cur) && p_dom.get(cur).type == NODE_ELEMENT; cur = p_dom.get(cur).parent) {
		const int32_t s = p_dom.get(cur).style_index;
		if (p_result.styles.has_slot(s)) {
			styled_ancestor = cur;
			break;
		}
		chain.push_back(cur);
	}

	AncestorFilter local_filter;
	const NodeId filter_start = chain.is_empty() ? p_dom.get(p_node).parent : styled_ancestor;
	for (NodeId a = filter_start; a != INVALID_NODE && p_dom.is_alive(a); a = p_dom.get(a).parent) {
		const Node &an = p_dom.get(a);
		if (an.type != NODE_ELEMENT) {
			continue;
		}
		local_filter.add(hash_tag(an.tag));
		if (an.id != StringName()) {
			local_filter.add(hash_id(I.quirk_name(an.id)));
		}
		for (const StringName &c : an.classes) {
			local_filter.add(hash_class(I.quirk_name(c)));
		}
	}

	const float saved_root_fs = I.root_font_size;
	const ComputedStyle *parent_style = nullptr;
	int parent_kw = 3;
	ComputedStyle *right_parent = nullptr; // the styled ancestor with the map of custom properties it should have, when an update left it on another
	if (styled_ancestor != INVALID_NODE) {
		const int32_t aslot = p_dom.get(styled_ancestor).style_index;
		parent_style = &p_result.styles[aslot];
		parent_kw = p_result.styles.entry(aslot).keyword;
		const ComputedStyle *authority = I.customs_authority(p_dom, p_result, styled_ancestor, parent_style);
		if (authority->custom_properties != parent_style->custom_properties) {
			right_parent = memnew(ComputedStyle(*parent_style));
			right_parent->custom_properties = authority->custom_properties;
			parent_style = right_parent;
		}
	}

	CascadeResult local_cascade;
	ComputedStyle *buf_a = nullptr;
	ComputedStyle *buf_b = nullptr;
	const ComputedStyle *elem_style = parent_style;
	int elem_kw = parent_kw;
	const NodeId doc = p_dom.get_document();
	static const StringName body_tag("body");
	static const StringName select_tag("select");
	static const StringName option_tag("option");
	static const StringName optgroup_tag("optgroup");
	static const StringName picker_tag("-godot-pe-picker");

	for (int i = (int)chain.size() - 1; i >= 0; i--) {
		const NodeId n = chain[i];
		const Node &nn = p_dom.get(n);
		const NodeId p = nn.parent;
		ComputedStyle *out_buf = nullptr;
		if (i == 0 && p_pseudo == PSEUDO_ELEMENT_NONE) {
			out_buf = &r_style;
		} else {
			const bool use_a = (i & 1) == 0;
			if (use_a) {
				if (!buf_a) {
					buf_a = memnew(ComputedStyle);
				}
				out_buf = buf_a;
			} else {
				if (!buf_b) {
					buf_b = memnew(ComputedStyle);
				}
				out_buf = buf_b;
			}
		}

		const ComputedStyle *eff_parent = parent_style;
		int eff_parent_kw = parent_kw;
		ComputedStyle *picker_buf = nullptr;
		if (eff_parent && p != INVALID_NODE && p_dom.is_alive(p) && p_dom.get(p).type == NODE_ELEMENT && p_dom.get(p).tag == select_tag && !p_dom.get(p).internal) {
			if (!nn.internal && (nn.tag == option_tag || nn.tag == optgroup_tag)) {
				for (NodeId pk = p_dom.get(p).first_child; pk != INVALID_NODE; pk = p_dom.get(pk).next_sibling) {
					if (p_dom.get(pk).internal && p_dom.get(pk).tag == picker_tag) {
						CascadeResult picker_cascade;
						I.collect_matches(p_dom, pk, PSEUDO_ELEMENT_NONE, &local_filter, picker_cascade, eff_parent);
						picker_buf = memnew(ComputedStyle);
						int pkw = 3;
						I.compute_style(p_dom, pk, eff_parent, eff_parent_kw, PSEUDO_ELEMENT_NONE, picker_cascade, *picker_buf, pkw);
						if (picker_buf->appearance == 2) {
							eff_parent = picker_buf;
							eff_parent_kw = pkw;
						}
						break;
					}
				}
			}
		}

		local_cascade.clear();
		I.collect_matches(p_dom, n, PSEUDO_ELEMENT_NONE, &local_filter, local_cascade, eff_parent);
		int kw = 3;
		I.compute_style(p_dom, n, eff_parent, eff_parent_kw, PSEUDO_ELEMENT_NONE, local_cascade, *out_buf, kw);

		// Script Web Animations remain active on display: none elements and descendants (Web Animations 1).
		if (const ElementAnim *ea = I.anims.getptr(n)) {
			if (!ea->scripts.is_empty()) {
				ElementAnim *tmp = memnew(ElementAnim);
				tmp->base = *out_buf;
				tmp->has_base = true;
				tmp->scripts = ea->scripts;
				if (out_buf->custom_properties.is_valid()) {
					out_buf->custom_properties->flatten(tmp->base_custom);
				}
				I.script_rebuild_keyframes(p_dom, n, *out_buf, eff_parent, *tmp);
				ComputedStyle *anim_out = memnew(ComputedStyle(*out_buf));
				for (ScriptAnimation &sa : tmp->scripts) {
					if (sa.idle || sa.removed) {
						continue;
					}
					const double local_t = sa.clock.elapsed(I.now);
					const EffectResult er = css_effect_compute(sa.timing, true, local_t, sa.clock.rate < 0.0);
					if (er.has_progress && !sa.ra.keyframes.is_empty()) {
						I.anim_sample_keyframes(sa.ra, *tmp, *anim_out, er.progress, true, sa.composite);
					}
				}
				if (!tmp->custom_values.is_empty()) {
					Ref<CustomPropertyMap> cmap;
					cmap.instantiate();
					if (anim_out->custom_properties.is_valid()) {
						anim_out->custom_properties->flatten(cmap->values);
					}
					for (const KeyValue<StringName, CssTokenList> &kv : tmp->custom_values) {
						cmap->values[kv.key] = kv.value;
					}
					anim_out->custom_properties = cmap;
				}
				*out_buf = *anim_out;
				memdelete(anim_out);
				memdelete(tmp);
			}
		}

		if (picker_buf) {
			memdelete(picker_buf);
		}

		out_buf->overflow_propagated = false;
		if (parent_style && nn.tag == body_tag && p != INVALID_NODE && p_dom.get(p).parent == doc && n == p_dom.get_body() && parent_style->overflow_x == OVERFLOW_VISIBLE && parent_style->overflow_y == OVERFLOW_VISIBLE && out_buf->display != DISPLAY_NONE && (out_buf->overflow_x != OVERFLOW_VISIBLE || out_buf->overflow_y != OVERFLOW_VISIBLE)) {
			out_buf->overflow_propagated = true;
			out_buf->propagated_overflow_x = out_buf->overflow_x;
			out_buf->propagated_overflow_y = out_buf->overflow_y;
			out_buf->overflow_x = OVERFLOW_VISIBLE;
			out_buf->overflow_y = OVERFLOW_VISIBLE;
		}

		elem_style = out_buf;
		elem_kw = kw;
		if (i > 0) {
			local_filter.add(hash_tag(nn.tag));
			if (nn.id != StringName()) {
				local_filter.add(hash_id(I.quirk_name(nn.id)));
			}
			for (const StringName &c : nn.classes) {
				local_filter.add(hash_class(I.quirk_name(c)));
			}
			parent_style = out_buf;
			parent_kw = kw;
		}
	}

	bool ok = true;
	if (p_pseudo == PSEUDO_ELEMENT_NONE) {
		if (r_font_keyword) {
			*r_font_keyword = elem_kw;
		}
	} else {
		local_cascade.clear();
		I.collect_matches(p_dom, p_node, p_pseudo, &local_filter, local_cascade, elem_style);
		if (p_pseudo == PSEUDO_ELEMENT_FIRST_LINE || p_pseudo == PSEUDO_ELEMENT_FIRST_LETTER) {
			first_part_filter(local_cascade, p_pseudo == PSEUDO_ELEMENT_FIRST_LETTER);
		}
		if (local_cascade.touched.is_empty()) {
			ok = false;
		} else {
			int pkw = 3;
			I.compute_style(p_dom, p_node, elem_style, elem_kw, p_pseudo, local_cascade, r_style, pkw);
			if ((p_pseudo == PSEUDO_ELEMENT_BEFORE || p_pseudo == PSEUDO_ELEMENT_AFTER) && r_style.content_none) {
				ok = false;
			} else if (r_font_keyword) {
				*r_font_keyword = pkw;
			}
		}
	}

	I.root_font_size = saved_root_fs;
	if (right_parent) {
		memdelete(right_parent);
	}
	if (buf_a) {
		memdelete(buf_a);
	}
	if (buf_b) {
		memdelete(buf_b);
	}
	return ok;
}

String StyleEngine::get_computed_value_text(const Dom &p_dom, const StyleResult &p_result, NodeId p_node, const StringName &p_property) const {
	const ComputedStyle *s = p_result.get(p_dom, p_node);
	if (s) {
		if (String(p_property).begins_with("--")) {
			s = impl->customs_authority(p_dom, p_result, p_node, s);
		}
		return get_property_value_text(*s, p_property);
	}
	ComputedStyle *on_demand = memnew(ComputedStyle);
	String text;
	if (compute_on_demand(p_dom, p_result, p_node, *on_demand)) {
		text = get_property_value_text(*on_demand, p_property);
	}
	memdelete(on_demand);
	return text;
}

Vector<MatchedDeclaration> StyleEngine::get_matched_declarations(const Dom &p_dom, NodeId p_node, PseudoElement p_pseudo) const {
	Impl &I = *impl;
	I.ensure_index();
	struct Entry {
		MatchedDeclaration md;
		uint64_t rank;
		uint16_t props[8];
		int prop_count = 0;
		StringName custom;
	};
	LocalVector<Entry> entries;
	auto add = [&](const DeclSet &set, uint32_t spec, bool inl, uint32_t distance) {
		if (set.starting) {
			return;
		}
		for (const ExpandedDecl &d : set.decls) {
			uint64_t rank = I.rank_of(d, set, spec, inl, distance);
			Entry e;
			e.md.sheet = set.sheet;
			e.md.rule_index = set.rule_index;
			e.md.declaration_index = set.origin == ORIGIN_PRESENTATIONAL ? -1 : d.decl_index;
			e.md.specificity = spec;
			e.md.origin = set.origin;
			e.rank = rank;
			if (d.prop == CSS_PROP_CUSTOM) {
				e.custom = d.custom;
			} else if (d.prop < CSS_PROP_LONGHAND_COUNT) {
				e.props[e.prop_count++] = d.prop;
			} else if (d.prop < CSS_PROP_COUNT) {
				const CssPropertyInfo &info = css_property_table[d.prop];
				for (int i = 0; i < info.longhand_count && i < 8; i++) {
					e.props[e.prop_count++] = css_shorthand_longhands[info.longhand_start + i];
				}
			}
			entries.push_back(e);
		}
	};
	each_match(I, p_dom, p_node, p_pseudo, nullptr, [&](const IndexedSelector &s, const DeclSet &set, uint32_t p_distance) { add(set, s.specificity, false, p_distance); });
	const DeclSet *hints = p_pseudo == PSEUDO_ELEMENT_NONE ? I.get_hint_set(p_dom, p_node) : nullptr;
	if (hints) {
		add(*hints, 0, false, UINT32_MAX);
	}
	const DeclSet *inl = p_pseudo == PSEUDO_ELEMENT_NONE ? I.get_inline_set(p_dom, p_node) : nullptr;
	if (inl) {
		add(*inl, 0, true, UINT32_MAX);
	}
	// A declaration is overridden when, for every property it sets, another has a higher rank.
	for (uint32_t i = 0; i < entries.size(); i++) {
		bool wins = false;
		if (entries[i].custom != StringName()) {
			wins = true;
			for (uint32_t j = 0; j < entries.size(); j++) {
				if (entries[j].custom == entries[i].custom && entries[j].rank > entries[i].rank) {
					wins = false;
				}
			}
		} else {
			for (int k = 0; k < entries[i].prop_count && !wins; k++) {
				bool top = true;
				for (uint32_t j = 0; j < entries.size(); j++) {
					if (j == i) {
						continue;
					}
					for (int m = 0; m < entries[j].prop_count; m++) {
						if (entries[j].props[m] == entries[i].props[k] && entries[j].rank > entries[i].rank) {
							top = false;
						}
					}
				}
				wins = top;
			}
		}
		entries[i].md.overridden = !wins;
	}
	struct RankCmp {
		bool operator()(const Entry &a, const Entry &b) const { return a.rank > b.rank; }
	};
	entries.sort_custom<RankCmp>();
	Vector<MatchedDeclaration> out;
	for (const Entry &e : entries) {
		out.push_back(e.md);
	}
	return out;
}

Vector<MatchedRule> StyleEngine::get_matched_rules(const Dom &p_dom, NodeId p_node) const {
	Impl &I = *impl;
	I.ensure_index();
	Vector<MatchedRule> out;
	// One entry per rule: the strongest selector of it that matches.
	auto add = [&](const DeclSet &p_set, uint32_t p_specificity) {
		for (MatchedRule &m : out) {
			if (m.sheet == p_set.sheet && m.rule_index == p_set.rule_index) {
				m.specificity = MAX(m.specificity, p_specificity);
				return;
			}
		}
		MatchedRule m;
		m.sheet = p_set.sheet;
		m.rule_index = p_set.rule_index;
		m.specificity = p_specificity;
		m.origin = p_set.origin;
		m.declaration_count = p_set.decls.size();
		out.push_back(m);
	};
	each_match(I, p_dom, p_node, PSEUDO_ELEMENT_NONE, nullptr, [&](const IndexedSelector &s, const DeclSet &set, uint32_t) {
		if (!set.starting) {
			add(set, s.specificity);
		}
	});
	// The rules with no declarations are in no bucket: test their selectors one by one (there are few).
	const Node &n = p_dom.get(p_node);
	const Impl::RuleIndex *indexes[2] = { I.ua_index ? &I.ua_index->rules : nullptr, &I.tix().rules };
	for (const Impl::RuleIndex *R : indexes) {
		if (!R) {
			continue;
		}
		for (const IndexedSelector &s : R->empty_selectors) {
			if (s.pseudo != PSEUDO_ELEMENT_NONE || n.internal) {
				continue;
			}
			const DeclSet &set = R->empty_sets[s.set];
			uint32_t distance = UINT32_MAX;
			if (set.scope_conds.is_empty()) {
				if (!css_selector_matches(*s.selector, p_dom, p_node)) {
					continue;
				}
			} else if (!I.scoped_match(p_dom, p_node, *s.selector, set, distance)) {
				continue;
			}
			if (!set.container_conds.is_empty() && !I.container_conditions_match(p_dom, p_node, PSEUDO_ELEMENT_NONE, set)) {
				continue;
			}
			add(set, s.specificity);
		}
	}
	return out;
}

String css_get_ua_stylesheet_text() {
	return String::utf8(css_ua_stylesheet_text) + "\n" + String::utf8(css_ua_media_text);
}

} // namespace HtmlUI
