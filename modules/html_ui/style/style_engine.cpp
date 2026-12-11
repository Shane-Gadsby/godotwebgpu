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

#include "style_engine_impl.h"

#include "ua_stylesheet.gen.h"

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

struct CustomLookup : VarLookup {
	const CustomPropertyMap *map;
	CustomLookup(const CustomPropertyMap *p_map) :
			map(p_map) {}
	const CssTokenList *lookup(const StringName &p_name) override {
		return map ? map->values.getptr(p_name) : nullptr;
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

	const CssTokenList *lookup(const StringName &p_name) override {
		const Winner *w = raw->getptr(p_name);
		if (w) {
			resolve(p_name, *w);
			if (invalid.has(p_name)) {
				return nullptr;
			}
		}
		return out->values.getptr(p_name);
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
				const CssTokenList *pv = parent ? parent->values.getptr(p_name) : nullptr;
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
		if (ok) {
			out->values[p_name] = value;
		} else {
			out->values.erase(p_name);
		}
	}
};

template <typename F>
void each_match(StyleEngine::Impl &I, const Dom &p_dom, NodeId p_node, PseudoElement p_pseudo, const AncestorFilter *p_filter, F p_fn) {
	const Node &n = p_dom.get(p_node);
	auto try_list = [&](const LocalVector<int> &p_list) {
		for (int si : p_list) {
			const IndexedSelector &s = I.selectors[si];
			if (s.pseudo != p_pseudo) {
				continue;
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
			if (!css_selector_matches(*s.selector, p_dom, p_node)) {
				continue;
			}
			p_fn(s, I.sets[s.set]);
		}
	};
	if (n.id != StringName()) {
		const LocalVector<int> *l = I.by_id.getptr(n.id);
		if (l) {
			try_list(*l);
		}
	}
	for (const StringName &c : n.classes) {
		const LocalVector<int> *l = I.by_class.getptr(c);
		if (l) {
			try_list(*l);
		}
	}
	if (n.tag != StringName()) {
		const LocalVector<int> *l = I.by_tag.getptr(n.tag);
		if (l) {
			try_list(*l);
		}
	}
	try_list(I.universal);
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
			if (ss.argument) {
				for (const Selector &inner : ss.argument->selectors) {
					if (selector_is_structural(inner)) {
						return true;
					}
				}
			}
		}
	}
	return false;
}

} // namespace

// ---- Validation helpers shared with @supports and script-set properties ----

bool css_declaration_is_valid(const StringName &p_name, const CssTokenList &p_value) {
	if (String(p_name).begins_with("--")) {
		return true;
	}
	CssProp p = css_property_from_name(p_name);
	if (p == CSS_PROP_INVALID || p_value.is_empty()) {
		return false;
	}
	if (css_has_var(p_value) || is_css_wide(p_value.ptr(), p_value.size())) {
		return true;
	}
	ComputedStyle scratch;
	StyleContext ctx;
	ctx.style = &scratch;
	if (!css_is_shorthand(p)) {
		return css_apply_longhand(p, p_value.ptr(), p_value.size(), ctx);
	}
	Vector<LonghandValue> parts;
	if (!css_expand_shorthand(p, p_value, ctx, parts)) {
		return false;
	}
	for (const LonghandValue &lv : parts) {
		ComputedStyle s2;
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
	c.viewport_w = env.viewport_size.x;
	c.viewport_h = env.viewport_size.y;
	c.base_path = &base_path;
	c.dom = p_dom;
	c.node = p_node;
	return c;
}

void StyleEngine::Impl::expand_declaration(const CssDeclaration &d, int p_index, const String *p_base, LocalVector<ExpandedDecl> &r_out) {
	ExpandedDecl e;
	e.important = d.important;
	e.decl_index = p_index;
	e.base_path = p_base;
	String name = d.name;
	if (name.begins_with("--")) {
		e.prop = CSS_PROP_CUSTOM;
		e.custom = d.name;
		e.value = d.value;
		e.has_var = css_has_var(d.value);
		e.seq = next_seq++;
		r_out.push_back(e);
		return;
	}
	CssProp p = css_property_from_name(d.name);
	if (p == CSS_PROP_INVALID || d.value.is_empty()) {
		return;
	}
	bool has_var = css_has_var(d.value);
	bool wide = is_css_wide(d.value.ptr(), d.value.size());
	ComputedStyle scratch;
	StyleContext ctx = make_context(scratch, nullptr, nullptr, INVALID_NODE);
	ctx.base_path = p_base;
	if (!css_is_shorthand(p)) {
		if (!has_var && !wide && !css_apply_longhand(p, d.value.ptr(), d.value.size(), ctx)) {
			return;
		}
		e.prop = p;
		e.value = d.value;
		e.has_var = has_var;
		e.seq = next_seq++;
		r_out.push_back(e);
		return;
	}
	const CssPropertyInfo &info = css_property_table[p];
	if (has_var) {
		e.prop = p;
		e.value = d.value;
		e.has_var = true;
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
		ComputedStyle s2;
		ctx.style = &s2;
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

void StyleEngine::Impl::add_style_rule(const CssStyleSheetData *p_sheet, int p_rule, CascadeOrigin p_origin) {
	const CssRule &rule = p_sheet->rules[p_rule];
	if (rule.selectors.selectors.is_empty()) {
		return;
	}
	DeclSet set;
	set.sheet = p_sheet;
	set.rule_index = p_rule;
	set.origin = p_origin;
	const String *base = p_sheet->source_path.is_empty() ? &base_path : &p_sheet->source_path;
	for (int i = 0; i < rule.declarations.size(); i++) {
		expand_declaration(rule.declarations[i], i, base, set.decls);
	}
	if (set.decls.is_empty()) {
		return;
	}
	int set_index = sets.size();
	sets.push_back(set);
	for (const Selector &sel : rule.selectors.selectors) {
		if (sel.compounds.is_empty()) {
			continue;
		}
		IndexedSelector is;
		is.selector = &sel;
		is.set = set_index;
		is.specificity = sel.specificity;
		is.pseudo = sel.pseudo_element;
		const CompoundSelector &subject = sel.compounds[sel.compounds.size() - 1];
		for (const SimpleSelector &ss : subject.simple) {
			if (is.pseudo == PSEUDO_ELEMENT_NONE && ss.type == SEL_PSEUDO_ELEMENT) {
				is.pseudo = ss.pseudo_element;
			}
		}
		if (is.pseudo != PSEUDO_ELEMENT_NONE) {
			has_pseudo_rules[is.pseudo] = true;
		}
		// Ancestor hashes: required ids/classes/tags of compounds reached through descendant/child combinators.
		int i = sel.compounds.size() - 1;
		while (i > 0 && is.hash_count < 4 && (sel.compounds[i].combinator == COMBINATOR_DESCENDANT || sel.compounds[i].combinator == COMBINATOR_CHILD)) {
			const CompoundSelector &anc = sel.compounds[i - 1];
			for (int pass = 0; pass < 3 && is.hash_count < 4; pass++) {
				for (const SimpleSelector &ss : anc.simple) {
					if (is.hash_count >= 4) {
						break;
					}
					if (pass == 0 && ss.type == SEL_ID) {
						is.hashes[is.hash_count++] = hash_id(ss.name);
					} else if (pass == 1 && ss.type == SEL_CLASS) {
						is.hashes[is.hash_count++] = hash_class(ss.name);
					} else if (pass == 2 && ss.type == SEL_TYPE) {
						is.hashes[is.hash_count++] = hash_tag(ss.name);
					}
				}
			}
			i--;
		}
		if (sel.compounds.size() > 1) {
			for (int c = 1; c < sel.compounds.size(); c++) {
				if (sel.compounds[c].combinator == COMBINATOR_DESCENDANT || sel.compounds[c].combinator == COMBINATOR_CHILD) {
					has_ancestor_deps = true;
				}
			}
		}
		if (selector_is_structural(sel)) {
			has_structural = true;
		}
		// Bucket by the subject's most selective simple selector.
		int idx = selectors.size();
		selectors.push_back(is);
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
		if (key_id) {
			by_id[key_id->name].push_back(idx);
		} else if (key_class) {
			by_class[key_class->name].push_back(idx);
		} else if (key_tag) {
			by_tag[key_tag->name].push_back(idx);
		} else {
			universal.push_back(idx);
		}
	}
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
			if (css_media_query_matches(r.prelude, env)) {
				for (int c : r.child_rules) {
					walk_rule(p_sheet, c, p_origin, p_depth + 1);
				}
			}
			break;
		case CSS_RULE_SUPPORTS:
			if (css_supports_condition_matches(r.prelude)) {
				for (int c : r.child_rules) {
					walk_rule(p_sheet, c, p_origin, p_depth + 1);
				}
			}
			break;
		case CSS_RULE_CONTAINER:
			// Container queries are parsed but never match (no container size is known to the style engine yet).
			break;
		case CSS_RULE_KEYFRAMES:
			keyframes[StringName(r.name)] = &r;
			break;
		case CSS_RULE_FONT_FACE:
			font_faces.push_back(&r);
			break;
		case CSS_RULE_PROPERTY: {
			RegisteredProperty rp;
			for (const CssDeclaration &d : r.declarations) {
				if (d.name == StringName("inherits")) {
					rp.inherits = !(d.value.size() > 0 && css_ascii_eq(d.value[0].value, "false"));
				} else if (d.name == StringName("initial-value")) {
					rp.has_initial = true;
					rp.initial = d.value;
				}
			}
			registered[StringName(r.name)] = rp;
			break;
		}
		default:
			break;
	}
}

void StyleEngine::Impl::register_sheet(const CssStyleSheetData *p_sheet, CascadeOrigin p_origin) {
	if (!p_sheet) {
		return;
	}
	for (int r : p_sheet->top_level) {
		walk_rule(p_sheet, r, p_origin, 0);
	}
}

void StyleEngine::Impl::rebuild_index() {
	sets.clear();
	selectors.clear();
	by_id.clear();
	by_class.clear();
	by_tag.clear();
	universal.clear();
	keyframes.clear();
	font_faces.clear();
	registered.clear();
	for (int i = 0; i < 8; i++) {
		has_pseudo_rules[i] = false;
	}
	has_ancestor_deps = false;
	has_structural = false;
	next_seq = 1;
	inline_cache.clear();
	if (ua_enabled) {
		if (!ua_parsed) {
			css_parse_stylesheet(String::utf8(css_ua_stylesheet_text), ua_sheet);
			ua_parsed = true;
		}
		register_sheet(&ua_sheet, ORIGIN_USER_AGENT);
	}
	for (const StyleSheetEntry &e : sheets) {
		register_sheet(e.sheet, e.origin);
	}
	index_valid = true;
}

void StyleEngine::Impl::ensure_index() {
	if (!index_valid) {
		rebuild_index();
		force_full = true;
	}
}

const DeclSet *StyleEngine::Impl::get_inline_set(const Dom &p_dom, NodeId p_node) {
	const String *style = p_dom.get_attribute(p_node, StringName("style"));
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

// ---- Cascade ----

void StyleEngine::Impl::consider(CascadeResult &c, const ExpandedDecl &d, const DeclSet *p_set, uint32_t p_specificity, bool p_inline) {
	bool ua = p_set->origin == ORIGIN_USER_AGENT;
	int tier = d.important ? (ua ? 4 : 3) : (ua ? 0 : 1);
	uint64_t rank = (uint64_t(tier) << 56) | (uint64_t(p_inline ? 1 : 0) << 55) | (uint64_t(p_specificity & 0x3FFFFFFF) << 24) | uint64_t(d.seq & 0xFFFFFF);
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

void StyleEngine::Impl::collect_matches(const Dom &p_dom, NodeId p_node, PseudoElement p_pseudo, const AncestorFilter *p_filter, CascadeResult &r_out) {
	each_match(*this, p_dom, p_node, p_pseudo, p_filter, [&](const IndexedSelector &s, const DeclSet &set) {
		for (const ExpandedDecl &d : set.decls) {
			consider(r_out, d, &set, s.specificity, false);
		}
	});
	if (p_pseudo == PSEUDO_ELEMENT_NONE) {
		const DeclSet *inl = get_inline_set(p_dom, p_node);
		if (inl) {
			for (const ExpandedDecl &d : inl->decls) {
				consider(r_out, d, inl, 0, true);
			}
		}
	}
}

void StyleEngine::Impl::apply_plain_declarations(const Vector<CssDeclaration> &p_decls, const String *p_base, ComputedStyle &r_style, const ComputedStyle *p_parent, const Dom *p_dom, NodeId p_node) {
	StyleContext ctx = make_context(r_style, p_parent, p_dom, p_node);
	ctx.base_path = p_base ? p_base : &base_path;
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
	s = css_initial_style();
	bool is_root = !p_parent && p_pseudo == PSEUDO_ELEMENT_NONE;
	if (p_parent) {
		css_style_inherit_from(*p_parent, s);
	}
	r_kw = p_parent ? p_parent_kw : 3;
	StyleContext ctx = make_context(s, p_parent, &p_dom, p_node);
	if (is_root) {
		ctx.root_font_size = 16.0f;
	}

	// Custom properties.
	bool build_custom = !cr.custom.is_empty() || (!p_parent && !registered.is_empty());
	if (!build_custom && p_parent && !registered.is_empty()) {
		for (const KeyValue<StringName, RegisteredProperty> &kv : registered) {
			if (!kv.value.inherits) {
				build_custom = true;
				break;
			}
		}
	}
	if (build_custom) {
		CustomResolver cres;
		cres.raw = &cr.custom;
		cres.parent = p_parent && p_parent->custom_properties.is_valid() ? p_parent->custom_properties.ptr() : nullptr;
		cres.out.instantiate();
		if (cres.parent) {
			cres.out->values = cres.parent->values;
		}
		for (const KeyValue<StringName, RegisteredProperty> &kv : registered) {
			if (!kv.value.inherits) {
				cres.out->values.erase(kv.key);
			}
			if (kv.value.has_initial && !cres.out->values.has(kv.key) && (!kv.value.inherits || !p_parent || !cres.parent)) {
				cres.out->values[kv.key] = kv.value.initial;
			}
		}
		for (const KeyValue<StringName, Winner> &kv : cr.custom) {
			cres.resolve(kv.key, kv.value);
		}
		s.custom_properties = cres.out;
	}

	CustomLookup lookup(s.custom_properties.ptr());
	int count;
	const uint16_t *order = css_property_apply_order(count);
	for (int oi = 0; oi < count; oi++) {
		CssProp p = (CssProp)order[oi];
		const Winner &w = cr.winners[p];
		if (w.decl) {
			int depth = 0;
			const Winner *cur = &w;
			while (cur) {
				const ExpandedDecl &d = *cur->decl;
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
					css_copy_property(p, *unset_src, s);
					if (p == CSS_PROP_FONT_SIZE) {
						r_kw = css_is_inherited(p) && p_parent ? p_parent_kw : 3;
					}
					break;
				}
				int which = -1;
				if (is_css_wide(toks, n, &which)) {
					if (which >= 3) { // revert, revert-layer
						const Winner &ua = cr.ua_winners[p];
						if (cur->set->origin != ORIGIN_USER_AGENT && ua.decl && depth == 0) {
							cur = &ua;
							depth++;
							continue;
						}
						which = 2; // unset
					}
					const ComputedStyle *src = which == 0 ? &css_initial_style() : (which == 1 ? (p_parent ? p_parent : &css_initial_style()) : unset_src);
					css_copy_property(p, *src, s);
					if (p == CSS_PROP_FONT_SIZE) {
						r_kw = (which == 0 || !p_parent) ? 3 : p_parent_kw;
					}
				} else {
					ctx.font_size_keyword = -1;
					if (!css_apply_longhand(p, toks, n, ctx)) {
						css_copy_property(p, *unset_src, s);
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
		if (p == CSS_PROP_FONT_SIZE) {
			css_apply_font_size_keyword(s, r_kw);
			if (is_root) {
				ctx.root_font_size = s.font_size;
				root_font_size = s.font_size;
			}
		} else if (p == CSS_PROP_COLOR) {
			for (int i = 0; i < 4; i++) {
				s.border_color[i] = s.color;
			}
			s.outline_color = s.color;
			s.text_decoration_color = s.color;
		}
	}
	css_style_finalize(s, p_parent, is_root);
}

// ---- StyleEngine ----

StyleEngine::StyleEngine() {
	impl = memnew(Impl);
}

StyleEngine::~StyleEngine() {
	memdelete(impl);
}

void StyleEngine::set_user_agent_sheet_enabled(bool p_enabled) {
	if (impl->ua_enabled != p_enabled) {
		impl->ua_enabled = p_enabled;
		impl->index_valid = false;
	}
}

void StyleEngine::set_sheets(const Vector<StyleSheetEntry> &p_sheets) {
	impl->sheets = p_sheets;
	impl->index_valid = false;
}

void StyleEngine::set_environment(const MediaEnvironment &p_env) {
	const MediaEnvironment &o = impl->env;
	bool same = o.viewport_size == p_env.viewport_size && o.device_pixel_ratio == p_env.device_pixel_ratio && o.prefers_dark == p_env.prefers_dark && o.prefers_reduced_motion == p_env.prefers_reduced_motion && o.input_gamepad == p_env.input_gamepad && o.hover == p_env.hover && o.pointer_fine == p_env.pointer_fine;
	impl->env = p_env;
	if (!same) {
		impl->index_valid = false;
	}
}

const MediaEnvironment &StyleEngine::get_environment() const {
	return impl->env;
}

void StyleEngine::set_document_base_path(const String &p_path) {
	if (impl->base_path != p_path) {
		impl->base_path = p_path;
		impl->index_valid = false;
	}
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

bool StyleEngine::update(Dom &p_dom, StyleResult &r_result, bool p_full) {
	Impl &I = *impl;
	I.ensure_index();
	bool full = p_full || I.force_full;
	I.force_full = false;
	if (!full && r_result.styles.size() > 2 * (int)p_dom.size() + 64) {
		full = true; // Compact: slots of destroyed elements are never reused.
	}
	if (full) {
		r_result.styles.clear();
		r_result.pseudo_styles.clear();
		r_result.pseudo_index.clear();
		I.font_keyword.clear();
		for (uint32_t i = 0; i < p_dom.size(); i++) {
			p_dom.get_mut(i).style_index = -1;
		}
	}
	const ComputedStyle *styles_before = r_result.styles.ptr();
	bool any_change = false;
	bool force_below = false;

	struct Frame {
		NodeId parent_node;
		NodeId next;
		int32_t slot;
		bool force;
		bool bloom;
	};
	LocalVector<Frame> stack;
	auto children_force = [&](NodeId parent, bool force) {
		if (!force && I.has_structural) {
			for (NodeId c = p_dom.get(parent).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
				const Node &cn = p_dom.get(c);
				if (cn.type == NODE_ELEMENT && ((cn.dirty & DIRTY_STYLE) || cn.style_index < 0)) {
					return true;
				}
			}
		}
		return force;
	};
	NodeId doc = p_dom.get_document();
	{
		Node &dn = p_dom.get_mut(doc);
		bool force = children_force(doc, full);
		dn.dirty &= ~(DIRTY_STYLE | DIRTY_CHILD_STYLE);
		stack.push_back({ doc, dn.first_child, -1, force, false });
	}
	I.filter = AncestorFilter();
	while (!stack.is_empty()) {
		Frame &top = stack[stack.size() - 1];
		if (top.next == INVALID_NODE) {
			if (top.bloom) {
				const Node &pn = p_dom.get(top.parent_node);
				I.filter.remove(hash_tag(pn.tag));
				if (pn.id != StringName()) {
					I.filter.remove(hash_id(pn.id));
				}
				for (const StringName &c : pn.classes) {
					I.filter.remove(hash_class(c));
				}
			}
			stack.resize(stack.size() - 1);
			continue;
		}
		NodeId child = top.next;
		top.next = p_dom.get(child).next_sibling;
		if (p_dom.get(child).type != NODE_ELEMENT) {
			continue;
		}
		bool parent_force = top.force || force_below;
		int32_t parent_slot = top.slot;
		NodeId parent_node = top.parent_node;
		Node &cn = p_dom.get_mut(child);
		bool child_dirty = (cn.dirty & DIRTY_CHILD_STYLE) != 0;
		bool need = parent_force || (cn.dirty & DIRTY_STYLE) || cn.style_index < 0;
		bool changed = false;
		int32_t slot = cn.style_index;
		if (need) {
			const ComputedStyle *parent_style = parent_slot >= 0 ? &r_result.styles[parent_slot] : nullptr;
			int parent_kw = parent_slot >= 0 ? (int)I.font_keyword[parent_slot] : 3;
			float old_root_fs = I.root_font_size;
			I.cascade.clear();
			I.collect_matches(p_dom, child, PSEUDO_ELEMENT_NONE, &I.filter, I.cascade);
			ComputedStyle ns;
			int kw;
			I.compute_style(p_dom, child, parent_style, parent_kw, PSEUDO_ELEMENT_NONE, I.cascade, ns, kw);
			if (!parent_style && I.root_font_size != old_root_fs) {
				force_below = true;
			}
			bool had_old = slot >= 0;
			uint8_t diff;
			I.anim_style_changed(p_dom, child, parent_style, had_old ? &r_result.styles[slot] : nullptr, ns, had_old);
			if (had_old) {
				diff = css_diff_styles(r_result.styles[slot], ns);
				r_result.styles.write[slot] = ns;
				I.font_keyword.write[slot] = (uint8_t)kw;
			} else {
				diff = STYLE_DIFF_LAYOUT | STYLE_DIFF_PAINT;
				slot = r_result.styles.size();
				r_result.styles.push_back(ns);
				I.font_keyword.push_back((uint8_t)kw);
				cn.style_index = slot;
			}
			// Pseudo-elements.
			for (int pe = PSEUDO_ELEMENT_BEFORE; pe <= PSEUDO_ELEMENT_MARKER; pe++) {
				uint64_t key = (uint64_t(child) << 8) | uint64_t(pe);
				const int32_t *existing = r_result.pseudo_index.getptr(key);
				bool present = false;
				if (I.has_pseudo_rules[pe]) {
					I.cascade.clear();
					I.collect_matches(p_dom, child, (PseudoElement)pe, &I.filter, I.cascade);
					if (!I.cascade.touched.is_empty()) {
						ComputedStyle ps;
						int pkw;
						I.compute_style(p_dom, child, &r_result.styles[slot], kw, (PseudoElement)pe, I.cascade, ps, pkw);
						if ((pe != PSEUDO_ELEMENT_BEFORE && pe != PSEUDO_ELEMENT_AFTER) || !ps.content_none) {
							present = true;
							if (existing && r_result.pseudo_styles[*existing].style_index >= 0) {
								int32_t ps_slot = r_result.pseudo_styles[*existing].style_index;
								diff |= css_diff_styles(r_result.styles[ps_slot], ps);
								r_result.styles.write[ps_slot] = ps;
							} else {
								int32_t ps_slot = r_result.styles.size();
								r_result.styles.push_back(ps);
								I.font_keyword.push_back((uint8_t)pkw);
								if (existing) {
									r_result.pseudo_styles.write[*existing].style_index = ps_slot;
								} else {
									StyleResult::PseudoStyle entry;
									entry.element = child;
									entry.which = (PseudoElement)pe;
									entry.style_index = ps_slot;
									r_result.pseudo_index[key] = r_result.pseudo_styles.size();
									r_result.pseudo_styles.push_back(entry);
								}
								diff |= STYLE_DIFF_LAYOUT | STYLE_DIFF_PAINT;
							}
						}
					}
				}
				if (!present && existing && r_result.pseudo_styles[*existing].style_index >= 0) {
					r_result.pseudo_styles.write[*existing].style_index = -1;
					diff |= STYLE_DIFF_LAYOUT | STYLE_DIFF_PAINT;
				}
			}
			if (diff & STYLE_DIFF_LAYOUT) {
				p_dom.mark_dirty(child, DIRTY_LAYOUT | DIRTY_PAINT);
			} else if (diff & STYLE_DIFF_PAINT) {
				p_dom.mark_dirty(child, DIRTY_PAINT);
			}
			changed = diff != 0;
			any_change = any_change || changed;
		}
		Node &cn2 = p_dom.get_mut(child);
		cn2.dirty &= ~(DIRTY_STYLE | DIRTY_CHILD_STYLE);
		bool descend = cn2.first_child != INVALID_NODE && (need || child_dirty || parent_force);
		(void)parent_node;
		if (descend) {
			bool force_children = children_force(child, need && (changed || I.has_ancestor_deps || I.has_structural));
			I.filter.add(hash_tag(cn2.tag));
			if (cn2.id != StringName()) {
				I.filter.add(hash_id(cn2.id));
			}
			for (const StringName &c : cn2.classes) {
				I.filter.add(hash_class(c));
			}
			stack.push_back({ child, cn2.first_child, slot, force_children, true });
		}
	}
	if (any_change && !full && styles_before && r_result.styles.ptr() != styles_before) {
		// The style array moved: boxes holding ComputedStyle pointers must be refreshed.
		NodeId root = p_dom.get_document_element();
		if (root != INVALID_NODE) {
			p_dom.mark_dirty(root, DIRTY_LAYOUT | DIRTY_PAINT);
		}
	}
	return any_change;
}

// ---- Script-set inline style ----

static String _declarations_to_text(const Vector<CssDeclaration> &p_decls) {
	String s;
	for (const CssDeclaration &d : p_decls) {
		if (!s.is_empty()) {
			s += " ";
		}
		s += String(d.name) + ": " + css_serialize_tokens(d.value) + (d.important ? " !important" : "") + ";";
	}
	return s;
}

void StyleEngine::set_inline_property(Dom &p_dom, NodeId p_node, const StringName &p_property, const String &p_value) {
	if (!p_dom.is_alive(p_node) || p_dom.get(p_node).type != NODE_ELEMENT) {
		return;
	}
	String name = p_property;
	if (!name.begins_with("--")) {
		name = name.to_lower();
	}
	const String *cur = p_dom.get_attribute(p_node, StringName("style"));
	Vector<CssDeclaration> decls;
	if (cur) {
		css_parse_declaration_list(*cur, decls);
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
		if (!css_declaration_is_valid(StringName(name), toks)) {
			return; // Invalid values are ignored, like CSSStyleDeclaration.setProperty.
		}
		nd.name = StringName(name);
		nd.value = toks;
		nd.important = important;
		add = true;
	}
	for (int i = decls.size() - 1; i >= 0; i--) {
		if (String(decls[i].name) == name) {
			decls.remove_at(i);
		}
	}
	if (add) {
		decls.push_back(nd);
	}
	if (decls.is_empty()) {
		if (cur) {
			p_dom.remove_attribute(p_node, StringName("style"));
		}
	} else {
		p_dom.set_attribute(p_node, StringName("style"), _declarations_to_text(decls));
	}
	p_dom.mark_dirty(p_node, DIRTY_STYLE);
}

String StyleEngine::get_inline_property(const Dom &p_dom, NodeId p_node, const StringName &p_property) const {
	if (!p_dom.is_alive(p_node)) {
		return String();
	}
	const String *cur = p_dom.get_attribute(p_node, StringName("style"));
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
			return css_serialize_tokens(decls[i].value) + (decls[i].important ? " !important" : "");
		}
	}
	return String();
}

String StyleEngine::get_computed_value_text(const Dom &p_dom, const StyleResult &p_result, NodeId p_node, const StringName &p_property) const {
	String name = p_property;
	const ComputedStyle *s = p_result.get(p_dom, p_node);
	if (!s) {
		return String();
	}
	if (name.begins_with("--")) {
		if (s->custom_properties.is_null()) {
			return String();
		}
		const CssTokenList *v = s->custom_properties->values.getptr(p_property);
		return v ? css_serialize_tokens(*v) : String();
	}
	CssProp p = css_property_from_name(StringName(name.to_lower()));
	if (p == CSS_PROP_INVALID) {
		return String();
	}
	return css_serialize_property(p, *s);
}

Vector<MatchedDeclaration> StyleEngine::get_matched_declarations(const Dom &p_dom, NodeId p_node) const {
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
	auto add = [&](const DeclSet &set, uint32_t spec, bool inl) {
		for (const ExpandedDecl &d : set.decls) {
			bool ua = set.origin == ORIGIN_USER_AGENT;
			int tier = d.important ? (ua ? 4 : 3) : (ua ? 0 : 1);
			uint64_t rank = (uint64_t(tier) << 56) | (uint64_t(inl ? 1 : 0) << 55) | (uint64_t(spec & 0x3FFFFFFF) << 24) | uint64_t(d.seq & 0xFFFFFF);
			Entry e;
			e.md.sheet = set.sheet;
			e.md.rule_index = set.rule_index;
			e.md.declaration_index = d.decl_index;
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
	each_match(I, p_dom, p_node, PSEUDO_ELEMENT_NONE, nullptr, [&](const IndexedSelector &s, const DeclSet &set) { add(set, s.specificity, false); });
	const DeclSet *inl = I.get_inline_set(p_dom, p_node);
	if (inl) {
		add(*inl, 0, true);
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

} // namespace HtmlUI
