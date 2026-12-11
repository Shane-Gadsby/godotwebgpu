/**************************************************************************/
/*  style_engine_impl.h                                                   */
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

#include "css_values.h"

// Private state of StyleEngine (style_engine.cpp, style_animation.cpp). Not a contract header.

namespace HtmlUI {

// One declaration after shorthand expansion and validation.
struct ExpandedDecl {
	uint16_t prop = CSS_PROP_INVALID; // A longhand, a shorthand (only when has_var: expanded at computed-value time), or CSS_PROP_CUSTOM.
	bool important = false;
	bool has_var = false;
	StringName custom; // CSS_PROP_CUSTOM: the property name.
	CssTokenList value;
	int decl_index = -1; // Index in the source rule's (or style attribute's) declaration list.
	uint32_t seq = 0; // Source order, global across sheets.
	const String *base_path = nullptr; // For url() resolution.
};

struct DeclSet {
	const CssStyleSheetData *sheet = nullptr; // nullptr for inline style
	int rule_index = -1;
	CascadeOrigin origin = ORIGIN_AUTHOR;
	LocalVector<ExpandedDecl> decls;
};

struct IndexedSelector {
	const Selector *selector = nullptr;
	int set = -1;
	uint32_t specificity = 0;
	PseudoElement pseudo = PSEUDO_ELEMENT_NONE;
	uint32_t hashes[4] = {};
	uint8_t hash_count = 0;
};

// Counting Bloom filter over the tags, ids and classes of the current element's ancestors.
struct AncestorFilter {
	uint8_t counters[1024] = {};
	static _FORCE_INLINE_ uint32_t h1(uint32_t h) { return h & 1023; }
	static _FORCE_INLINE_ uint32_t h2(uint32_t h) { return (h >> 10) & 1023; }
	void add(uint32_t p_hash) {
		if (counters[h1(p_hash)] < 255) {
			counters[h1(p_hash)]++;
		}
		if (counters[h2(p_hash)] < 255) {
			counters[h2(p_hash)]++;
		}
	}
	void remove(uint32_t p_hash) {
		if (counters[h1(p_hash)] > 0 && counters[h1(p_hash)] < 255) {
			counters[h1(p_hash)]--;
		}
		if (counters[h2(p_hash)] > 0 && counters[h2(p_hash)] < 255) {
			counters[h2(p_hash)]--;
		}
	}
	bool may_contain(uint32_t p_hash) const {
		return counters[h1(p_hash)] > 0 && counters[h2(p_hash)] > 0;
	}
};

struct Winner {
	uint64_t rank = 0;
	const ExpandedDecl *decl = nullptr;
	const DeclSet *set = nullptr;
};

struct CascadeResult {
	Winner winners[CSS_PROP_LONGHAND_COUNT];
	Winner ua_winners[CSS_PROP_LONGHAND_COUNT]; // Best user-agent declaration per longhand, for `revert`.
	LocalVector<uint16_t> touched;
	HashMap<StringName, Winner> custom;
	Vector<const DeclSet *> sets; // Every set that matched (for the editor).
	void clear() {
		for (uint16_t p : touched) {
			winners[p] = Winner();
			ua_winners[p] = Winner();
		}
		touched.clear();
		custom.clear();
		sets.clear();
	}
};

struct RegisteredProperty {
	bool inherits = true;
	bool has_initial = false;
	CssTokenList initial;
};

// Running transitions and animations of one element (style_animation.cpp).
struct RunningTransition {
	CssProp prop = CSS_PROP_INVALID;
	ComputedStyle from;
	ComputedStyle to;
	double start_time = 0.0;
	float duration = 0.0f;
	float delay = 0.0f;
	EasingFunction easing;
	float reversing_factor = 1.0f;
	bool finished = false;
};

struct KeyframeStyle {
	float offset = 0.0f;
	ComputedStyle style;
	EasingFunction easing; // Timing function of the interval that starts at this keyframe.
	bool has_easing = false;
	LocalVector<uint16_t> props; // Longhands the keyframe declares.
};

struct RunningAnimation {
	StringName name;
	AnimationDef def;
	double start_time = 0.0;
	double paused_at = -1.0; // Time the animation was paused, or -1.
	double paused_total = 0.0; // Accumulated paused duration.
	bool ended = false; // animationend sent (or not needed).
	Vector<KeyframeStyle> keyframes; // Sorted by offset, with implicit 0 and 1 keyframes.
	LocalVector<uint16_t> props; // Union of animated longhands.
};

struct ElementAnim {
	ComputedStyle base; // The cascade result, without animation values.
	Vector<RunningTransition> transitions;
	Vector<RunningAnimation> animations;
};

struct StyleEngine::Impl {
	bool ua_enabled = true;
	Vector<StyleSheetEntry> sheets;
	MediaEnvironment env;
	String base_path;
	bool force_full = true;

	CssStyleSheetData ua_sheet;
	bool ua_parsed = false;

	// Rule index.
	bool index_valid = false;
	LocalVector<DeclSet> sets;
	LocalVector<IndexedSelector> selectors;
	HashMap<StringName, LocalVector<int>> by_id;
	HashMap<StringName, LocalVector<int>> by_class;
	HashMap<StringName, LocalVector<int>> by_tag;
	LocalVector<int> universal;
	LocalVector<int> pseudo_selectors[8]; // The selectors of each pseudo-element, flat: only their own cascade asks for them.
	bool has_pseudo_rules[8] = {};
	bool has_ancestor_deps = false;
	bool has_structural = false; // A structural pseudo-class (:nth-child, :first-child, :empty...) in any selector.
	bool has_structural_nonsubject = false; // ... that a selector reads through a combinator or an argument: descendants of restyled siblings restyle too.
	bool has_attr_function = false; // attr() in a declaration of an element (not pseudo-element) rule: its computed style reads the element's attributes.
	bool has_inherit_keyword = false; // `inherit` on a property that does not inherit: a child reads its parent's computed value.

	// Selector invalidation (rebuild_index builds it): for each class/id/attribute/state that appears in a selector other
	// than in the subject's own compound, whether a change of it can alter the match of a descendant and/or of a following
	// sibling. A change nobody lists restyles only the element itself.
	enum : uint8_t {
		INV_DESCENDANTS = 1,
		INV_SIBLINGS = 2,
	};
	HashMap<StringName, uint8_t> inv_class;
	HashMap<StringName, uint8_t> inv_id;
	HashMap<StringName, uint8_t> inv_attr;
	uint8_t inv_class_any = 0, inv_id_any = 0, inv_attr_any = 0;
	uint16_t inv_state_descendants = 0, inv_state_siblings = 0;
	// A state pseudo-class (:hover, :focus...) on a compound that is not a selector's subject (`.slot:hover .tooltip`),
	// indexed by what it can reach, like Blink's invalidation sets: a state change on E only restyles the descendants
	// and following siblings that the selector's subject can be (its id, class or tag), and only when E matches the
	// compound the state sits on. A state inside :is()/:not() arguments keeps using inv_state_descendants/siblings.
	struct StateInvalidationSet {
		uint16_t bits = 0; // The ElementState bits of the compound's state pseudo-classes.
		uint8_t flags = 0; // INV_DESCENDANTS / INV_SIBLINGS.
		bool compound_empty = true; // Nothing but state pseudo-classes: every element matches.
		SimpleSelectorType key_type = SEL_UNIVERSAL; // The subject's id, class or tag; SEL_UNIVERSAL: none, the whole subtree.
		StringName key_name;
		Selector compound; // The compound without its state pseudo-classes, as a selector of its own.
	};
	LocalVector<StateInvalidationSet> state_sets;
	void register_invalidation(const Selector &p_selector);
	void register_invalidation_simple(const SimpleSelector &p_simple, uint8_t p_flags, bool p_state_indexed = false);
	void register_invalidation_all(const Selector &p_selector, uint8_t p_flags);
	uint8_t invalidation_flags(const StyleInvalidation &p_entry) const;
	void apply_invalidations(Dom &p_dom);
	bool inherited_differs(const ComputedStyle &p_old, const ComputedStyle &p_new, bool *r_only_custom = nullptr);
	ComputedStyle probe_a, probe_b;
	uint32_t next_seq = 1;
	HashMap<StringName, const CssRule *> keyframes;
	Vector<const CssRule *> font_faces;
	HashMap<StringName, RegisteredProperty> registered;

	// Inline style cache.
	struct InlineEntry {
		String source;
		DeclSet set;
		Vector<CssDeclaration> declarations;
	};
	HashMap<NodeId, InlineEntry> inline_cache;

	// Per computed style slot: font-size keyword (0..7, 8 none), for the monospace rule.
	Vector<uint8_t> font_keyword;

	// Style sharing (perf): elements whose cascade picked the same declarations and whose parents have the same computed
	// style get the same computed style, so it is computed once. A style's class id names what it was computed from (the
	// winning declarations and the parent's class id); styles that were not computed from a shareable cascade (inline
	// style, animation, the root) get an id of their own. Per computed style slot, parallel to the slot array.
	struct SharedStyle {
		ComputedStyle style;
		uint8_t keyword = 3;
		uint32_t class_id = 0;
		bool uses_customs = false;
	};
	HashMap<uint64_t, SharedStyle> shared_styles;
	Vector<uint32_t> style_class;
	Vector<uint8_t> style_uses_customs; // The cascade had var() or custom property declarations: custom property changes above recompute it.
	uint32_t next_style_class = 1;
	uint64_t cascade_signature(const CascadeResult &p_cascade) const;
	bool has_any_pseudo_rules() const {
		for (int i = 0; i < 8; i++) {
			if (has_pseudo_rules[i]) {
				return true;
			}
		}
		return false;
	}
	float root_font_size = 16.0f;

	// ---- Sibling and cousin style sharing (the fingerprint) ----
	// What a selector can read of an element, as far as the matcher goes: its tag, its id and classes when a selector names
	// them, the state bits selectors test, the results of the attribute selectors and the structural or content pseudo-classes
	// the stylesheets use (the "leaves" below), and, through combinators, the same of its ancestors. Two elements whose
	// chain of ancestors and themselves read the same on all of those are matched identically by every selector, except for
	// the sibling combinators (+ ~), which read previous siblings: a cascade that walked one is never taken as the donor of
	// a share (css_selector_sibling_combinator_steps()). So such an element takes the style of an earlier one of the same
	// fingerprint and the same parent style without matching a selector at all. The fingerprints of the chain are interned
	// (exact comparison, no hash trust) as FpNode ids.
	static constexpr int FP_MAX_LEAVES = 256;
	static constexpr int FP_WORDS = FP_MAX_LEAVES / 64;
	struct FpLeaf {
		const SimpleSelector *simple = nullptr;
		StringName tag; // The compound the leaf sits in demands this tag, id and these classes: elsewhere its result cannot matter.
		StringName id;
		LocalVector<StringName> classes;
	};
	struct FpNode {
		uint32_t parent = 0;
		uint32_t next_same_hash = 0; // 0 = end of chain (node 0 is the document).
		StringName tag;
		StringName id;
		LocalVector<StringName> classes; // Only those a selector names, sorted.
		uint16_t state = 0;
		bool is_root = false;
		uint64_t sig[FP_WORDS] = {};
	};
	bool sharing_enabled = true;
	bool fp_ok = true; // false: more leaves than fit; element sharing is off, the cascade-signature sharing still works.
	HashSet<StringName> fp_classes;
	HashSet<StringName> fp_ids;
	uint16_t fp_state_mask = 0;
	LocalVector<FpLeaf> fp_leaves;
	HashMap<String, int> fp_leaf_index; // Deduplicates leaves while indexing.
	HashMap<StringName, LocalVector<int>> fp_leaves_by_tag;
	LocalVector<int> fp_leaves_any; // Not attribute selectors.
	HashMap<StringName, LocalVector<int>> fp_leaves_by_attribute; // Attribute selectors by attribute name: absent, they are all false.
	FpNode fp_tmp;
	LocalVector<FpNode> fp_nodes; // Index 0: the document.
	HashMap<uint64_t, uint32_t> fp_head;
	struct ElementShare {
		uint64_t share_key = 0; // Into shared_styles.
		float root_font_size = 0.0f;
		uint8_t parent_kw = 0;
		bool sibling_dependent = false;
	};
	HashMap<uint64_t, ElementShare> element_shares; // (fingerprint id << 32 | parent style class) -> the donor's share_key.
	StyleEngine::SharingStats sharing_stats;
	void fp_collect_selector(const Selector &p_selector);
	void fp_add_leaf(const SimpleSelector &p_simple, const CompoundSelector &p_compound);
	void fp_reset();
	void fp_reset_tables();
	uint32_t fp_node_for(const Dom &p_dom, NodeId p_node, uint32_t p_parent_fp);

	// Animation.
	HashMap<NodeId, ElementAnim> anims;
	Vector<StyleEvent> events;
	double now = 0.0;

	// Scratch.
	CascadeResult cascade;
	AncestorFilter filter;

	// ---- index (style_engine.cpp) ----
	void ensure_index();
	void rebuild_index();
	void register_sheet(const CssStyleSheetData *p_sheet, CascadeOrigin p_origin);
	void walk_rule(const CssStyleSheetData *p_sheet, int p_rule, CascadeOrigin p_origin, int p_depth);
	void add_style_rule(const CssStyleSheetData *p_sheet, int p_rule, CascadeOrigin p_origin);
	void expand_declaration(const CssDeclaration &p_decl, int p_index, const String *p_base, LocalVector<ExpandedDecl> &r_out);
	const DeclSet *get_inline_set(const Dom &p_dom, NodeId p_node);

	// ---- cascade (style_engine.cpp) ----
	void collect_matches(const Dom &p_dom, NodeId p_node, PseudoElement p_pseudo, const AncestorFilter *p_filter, CascadeResult &r_out);
	void consider(CascadeResult &r_out, const ExpandedDecl &p_decl, const DeclSet *p_set, uint32_t p_specificity, bool p_inline);
	void compute_style(const Dom &p_dom, NodeId p_node, const ComputedStyle *p_parent, int p_parent_kw, PseudoElement p_pseudo, CascadeResult &p_cascade, ComputedStyle &r_style, int &r_kw);
	void apply_plain_declarations(const Vector<CssDeclaration> &p_decls, const String *p_base, ComputedStyle &r_style, const ComputedStyle *p_parent, const Dom *p_dom, NodeId p_node);
	StyleContext make_context(ComputedStyle &p_style, const ComputedStyle *p_parent, const Dom *p_dom, NodeId p_node) const;

	// ---- animation (style_animation.cpp) ----
	void anim_style_changed(Dom &p_dom, NodeId p_node, const ComputedStyle *p_parent, const ComputedStyle *p_old_displayed, ComputedStyle &r_new_base_and_displayed, bool p_had_old);
	void anim_apply_overlay(NodeId p_node, ElementAnim &r_anim, ComputedStyle &r_out);
	bool anim_update_element(Dom &p_dom, StyleResult &r_result, NodeId p_node, ElementAnim &r_anim);
};

} // namespace HtmlUI
