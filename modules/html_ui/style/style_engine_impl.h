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

#include "css_counter_style.h"
#include "css_values.h"

#include "core/templates/pair.h"
#include "core/templates/safe_refcount.h"

#include <atomic>

// Private state of StyleEngine (style_engine.cpp, style_animation.cpp). Not a contract header.

namespace HtmlUI {

// A declaration's typed value (ExpandedDecl::prepared). The user agent sheet is shared by every view and is typed only when a large page asks
// (prepare_ua_values()), maybe while another thread's view reads it: the store is a release and the load an acquire, so a reader sees either no
// value or a whole one.
class PreparedRef {
	std::atomic<const ComputedStyle *> value{ nullptr };

public:
	PreparedRef() {}
	PreparedRef(const PreparedRef &p_other) :
			value(p_other.load()) {}
	PreparedRef &operator=(const PreparedRef &p_other) {
		store(p_other.load());
		return *this;
	}
	const ComputedStyle *load() const { return value.load(std::memory_order_acquire); }
	void store(const ComputedStyle *p_value) { value.store(p_value, std::memory_order_release); }
};

// One declaration after shorthand expansion and validation.
struct ExpandedDecl {
	uint16_t prop = CSS_PROP_INVALID; // A longhand, a shorthand (only when has_var: expanded at computed-value time), or CSS_PROP_CUSTOM.
	bool important = false;
	bool has_var = false;
	bool revert_layer = false; // the value is `revert-layer`: the computed value depends on rules lower in the cascade than the winner
	bool uses_cq = false; // A container query length unit (cqw...) in the value: the computed value depends on the container's size.
	uint8_t tree_counts = 0; // CSS_TREE_INDEX and CSS_TREE_COUNT: the value has sibling-index() or sibling-count(), so its computed value depends on where the element stands (not kept in the user agent snapshot: the built-in sheet has none)
	uint16_t var_names = 0; // has_var: which custom properties the value reads (style_engine.cpp var_names_bloom(); 0: not known, any of them)
	StringName custom; // CSS_PROP_CUSTOM: the property name.
	CssTokenList value;
	// The value typed ahead of time (task 678): a style in which only this property's fields are set, made when the rule's index was
	// finalised, for a value that means the same to every element (css_value_is_context_free()). The cascade copies the property out of it
	// instead of parsing the tokens again for each element. Null: not typed (a var(), an em, a url() ...), parse it. Owned by the
	// PreparedValues of the RuleIndex the declaration is in, which is held for as long as the declaration is.
	PreparedRef prepared;
	int decl_index = -1; // Index in the source rule's (or style attribute's) declaration list.
	uint32_t seq = 0; // Source order, global across sheets.
	const String *base_path = nullptr; // For url() resolution.
};

// The styles that hold the typed values of an index's declarations (ExpandedDecl::prepared). A style holds one value of each property, so
// the values of a property go into different styles ("banks"): the first of a property in the first bank, its second distinct value in the
// second ... and a bank costs a style, not one per declaration; equal values of a property (a hundred `display: block`) share a place. Made
// once when the index is finalised and never changed after, so views read it without a lock. Reference counted, because an index is copied
// (a view's tables become the shared index) and its declarations keep pointing into the banks.
class PreparedValues {
	struct Block {
		LocalVector<ComputedStyle *> banks;
		uint16_t used[CSS_PROP_LONGHAND_COUNT] = {}; // banks holding a value of the property
		HashMap<String, const ComputedStyle *> by_value; // (property, tokens) -> the bank
		SafeNumeric<uint32_t> refs;
		~Block() {
			for (ComputedStyle *b : banks) {
				memdelete(b);
			}
		}
	};
	Block *block = nullptr;

	void release() {
		if (block && block->refs.decrement() == 0) {
			memdelete(block);
		}
		block = nullptr;
	}

public:
	static constexpr uint32_t MAX_BANKS = 1024; // 4 MB: a page with more distinct values of one property than that parses the rest
	PreparedValues() {}
	PreparedValues(const PreparedValues &p_other) :
			block(p_other.block) {
		if (block) {
			block->refs.increment();
		}
	}
	PreparedValues &operator=(const PreparedValues &p_other) {
		if (this != &p_other) {
			if (p_other.block) {
				p_other.block->refs.increment();
			}
			release();
			block = p_other.block;
		}
		return *this;
	}
	~PreparedValues() { release(); }
	void clear() { release(); }
	void ensure() {
		if (!block) {
			begin();
		}
	}
	void begin() {
		release();
		block = memnew(Block);
		block->refs.set(1);
	}
	uint32_t bank_count() const { return block ? block->banks.size() : 0; }
	// The bank that holds the value (key made by value_key()), or null when it has not been typed yet.
	const ComputedStyle *find(const String &p_key) const {
		const ComputedStyle *const *f = block ? block->by_value.getptr(p_key) : nullptr;
		return f ? *f : nullptr;
	}
	// A bank with room for a value of p_prop (null when the cap is reached). The caller applies the value to it and then add()s it.
	ComputedStyle *take(CssProp p_prop) {
		if (!block) {
			return nullptr;
		}
		const uint32_t slot = block->used[p_prop];
		if (slot >= block->banks.size()) {
			if (block->banks.size() >= MAX_BANKS) {
				return nullptr;
			}
			ComputedStyle *bank = memnew(ComputedStyle);
			*bank = css_initial_style();
			block->banks.push_back(bank);
		}
		return block->banks[slot];
	}
	void keep(CssProp p_prop, const String &p_key, const ComputedStyle *p_bank) {
		block->used[p_prop]++;
		block->by_value.insert(p_key, p_bank);
	}
	void remember_untyped(const String &p_key) { block->by_value.insert(p_key, nullptr); }
	bool knows(const String &p_key, const ComputedStyle *&r_bank) const {
		if (!block) {
			return false;
		}
		HashMap<String, const ComputedStyle *>::ConstIterator it = block->by_value.find(p_key);
		if (!it) {
			return false;
		}
		r_bank = it->value;
		return true;
	}
};

struct DeclSet {
	const CssStyleSheetData *sheet = nullptr; // nullptr for inline style
	int rule_index = -1;
	CascadeOrigin origin = ORIGIN_AUTHOR;
	LocalVector<ExpandedDecl> decls;
	// The @container conditions the rule sits in, outermost first (indices into Impl::container_conditions). Every one must
	// match the element's own nearest matching query container.
	LocalVector<int> container_conds;
	// @layer: the layer node the rule sits in (Impl::layer_nodes; 0 = unlayered); @scope: the enclosing scopes, outermost first
	// (Impl::scopes); @starting-style: the rule only applies to the style an element is first shown with.
	int layer = 0;
	LocalVector<int> scope_conds;
	bool starting = false;
	StringName confine_tag; // StyleSheetEntry::confine_tag
};

// One @layer: its place in the tree of layers, whose flattened order is the cascade order of layers (CSS Cascade 5, 6.4.2).
struct LayerNode {
	StringName name;
	int parent = -1;
	LocalVector<int> children;
};

// One @scope: the rules inside apply to elements that are descendants of a scoping root matching `start` (the document element
// when there is no prelude) and not inside a scoping limit matching `end` below it.
struct ScopeInfo {
	const SelectorList *start = nullptr;
	const SelectorList *end = nullptr;
};

// An @container rule: its prelude, the container name it asks for and the axes its size features read.
struct ContainerCondition {
	const CssRule *rule = nullptr;
	StringName name; // Empty: any query container.
	uint8_t axes = 0; // ContainerAxis bits.
};

// What the style engine knows of an element that is a query container: its type, names and, once layout has run, its size.
struct ContainerInfo {
	uint8_t axes = 0; // ContainerAxis bits the container contains.
	Vector<StringName> names;
	bool has_size = false;
	float width = 0.0f; // Content box, px.
	float height = 0.0f;
	float font_size = 16.0f;
	// Anchored containers: where layout placed the box against its anchor (set_anchored_state()).
	bool has_anchor_state = false;
	bool fallback_used = false;
	PositionTryOption fallback;
	uint8_t side = 0; // AnchorSide
	uint8_t corner = 0; // AnchorCorner
	uint8_t writing = 0; // AnchorWriting bits
};

struct IndexedSelector {
	const Selector *selector = nullptr;
	int set = -1;
	uint32_t specificity = 0;
	PseudoElement pseudo = PSEUDO_ELEMENT_NONE;
	uint32_t hashes[4] = {};
	uint8_t hash_count = 0;
	uint8_t native_mask = 0; // :-godot-native (1), -auto (2), -base (4), -themed (8: also dropped for an author-styled control and for base-select, whose look is its own), :-godot-vertical (16: only where the parent style has a vertical writing mode), :-godot-vertical-lr (32: vertical-lr), :-godot-dark (64: the parent style has a dark colour scheme): the rule applies only for those appearances (see collect_matches()).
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
	bool styled_control = false; // An author border or background took the native look of a themed control away (collect_matches()).
	bool revert_layer_seen = false; // a `revert-layer` declaration matched: no style sharing, the winners do not say what it rolls back to
	uint8_t tree_counts = 0; // a declaration that matched has sibling-index() or sibling-count() (ExpandedDecl::tree_counts): no style sharing, the computed value is the element's own
	bool starting = false; // collected with the @starting-style rules (what `revert-layer` re-collects with)
	void clear() {
		styled_control = false;
		for (uint16_t p : touched) {
			winners[p] = Winner();
			ua_winners[p] = Winner();
		}
		touched.clear();
		custom.clear();
		sets.clear();
		revert_layer_seen = false;
		tree_counts = 0;
	}
};

// Scratch that one call at a time needs (the styles a value is checked against, the two sides of a comparison, the winners of one element's
// cascade): kept per thread and shared by every engine on it, not carried by each view (58 KB of them in a view's engine). The style
// engine is entered by one call at a time on a thread, and none of these is held across a call into another engine; the cascade is leased
// (CascadeLease) because an update holds it while it styles element after element.
struct StyleScratch {
	ComputedStyle probe_a, probe_b; // inherited_differs()
	ComputedStyle expand_scratch, expand_scratch_part; // what expand_declaration() checks a value against
	ComputedStyle shader_syntax_scratch; // the style a --shader-* value is worked out against (a context for lengths and colours, never written)
	ComputedStyle anim_old_values; // The animated fields as they were before a tick, for the diff (anim_update_in_place())
	ComputedStyle script_under, script_from, script_to; // One longhand each: the value under a script animation and the two ends it composites (anim_sample_keyframes())
	// For each selector of the user-agent index and of a view's author index: the epoch of the cascade that tried it from a list a selector
	// can be in twice (each_match()). The epochs count up across the thread's engines, so what one wrote means nothing to the next.
	LocalVector<uint32_t> match_stamps[2];
	uint32_t match_epoch = 0;
};
bool keyframe_declarations_context_free(const Vector<CssDeclaration> &p_decls); // style_animation.cpp
StyleScratch &style_scratch(); // this thread's, made on first use
CascadeResult *cascade_scratch_take(); // a CascadeResult of this thread's pool, empty
void cascade_scratch_give(CascadeResult *p_cascade);
void style_scratch_release(); // frees this thread's scratch (the module's shutdown, before the StringName table goes)

// A valid @property registration (CSS Properties and Values API Level 1). `initial` is already a computed value.
struct RegisteredProperty {
	bool inherits = true;
	bool has_initial = false;
	CssTokenList initial;
	CssSyntax syntax;
};

// The local time of one animation (Web Animations "current time"), in seconds: it advances with the timeline times the playback rate,
// or holds while paused. Every kind of animation (transition, CSS animation, script animation) keeps one, so script can pause,
// seek and rescale them all the same way.
struct AnimClock {
	double local = 0.0; // The local time at `anchor`.
	double anchor = 0.0; // The timeline time `local` was taken at.
	double rate = 1.0;
	bool paused = false;
	double elapsed(double p_now) const { return paused ? local : local + (p_now - anchor) * rate; }
	void seek(double p_now, double p_local) {
		local = p_local;
		anchor = p_now;
	}
	void pause(double p_now) {
		if (!paused) {
			local = elapsed(p_now);
			anchor = p_now;
			paused = true;
		}
	}
	void resume(double p_now) {
		if (paused) {
			anchor = p_now;
			paused = false;
		}
	}
	void set_rate(double p_now, double p_rate) {
		local = elapsed(p_now);
		anchor = p_now;
		rate = p_rate;
	}
};

// A computed style that running transitions keep for what they run between. A style change that starts several transitions on an element
// (`transition: all`) gives them the same two styles, so they share one copy of each (a style is about 4.5 KB, and every property of a
// card that moves had two of its own).
class TransitionStyle {
	struct Block {
		ComputedStyle style;
		SafeNumeric<uint32_t> refs;
	};
	Block *block = nullptr;

	void release() {
		if (block && block->refs.decrement() == 0) {
			memdelete(block);
		}
		block = nullptr;
	}

public:
	TransitionStyle() {}
	explicit TransitionStyle(const ComputedStyle &p_style) {
		block = memnew(Block);
		block->style = p_style;
		block->refs.set(1);
	}
	TransitionStyle(const TransitionStyle &p_other) :
			block(p_other.block) {
		if (block) {
			block->refs.increment();
		}
	}
	TransitionStyle &operator=(const TransitionStyle &p_other) {
		if (this != &p_other) {
			if (p_other.block) {
				p_other.block->refs.increment();
			}
			release();
			block = p_other.block;
		}
		return *this;
	}
	~TransitionStyle() { release(); }
	bool is_valid() const { return block != nullptr; }
	const ComputedStyle &operator*() const { return block->style; }
	const ComputedStyle *operator->() const { return &block->style; }
	const void *identity() const { return block; }
};

// How a pair of values of a custom property mixes, worked out once (task 686, VAL-4): `lerp` holds the matched pair, null when the pair
// switches halfway. Made again when the registered properties change (`epoch`).
struct CustomLerpCache {
	bool ready = false;
	uint32_t epoch = 0;
	Ref<CssSyntaxLerp> lerp;
};

// Which custom properties a declaration or an element reads, as a small bloom: one bit of fifteen for a name, and the sixteenth for "any".
static constexpr uint16_t CUSTOMS_ANY = 0x8000;

static inline uint16_t custom_name_bit(const String &p_name) {
	return uint16_t(1u << (p_name.hash() % 15u));
}

// Running transitions and animations of one element (style_animation.cpp).
struct RunningTransition {
	uint32_t uid = 0; // The handle script holds (StyleEngine::get_animations()).
	AnimClock clock;
	CssProp prop = CSS_PROP_INVALID; // CSS_PROP_CUSTOM for a custom property: `custom` names it, custom_from/custom_to are its values.
	StringName custom;
	CssTokenList custom_from;
	CssTokenList custom_to;
	bool custom_has_from = false;
	bool custom_has_to = false;
	CustomLerpCache lerp; // how custom_from and custom_to mix
	TransitionStyle from; // the styles the property runs between: not for a custom property (custom_from and custom_to)
	TransitionStyle to;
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
	int8_t composite = -1; // Script animations: -1 the effect's, 0 replace, 1 add, 2 accumulate.
	LocalVector<uint16_t> props; // Longhands the keyframe declares.
	HashMap<StringName, CssTokenList> customs; // Custom properties the keyframe declares (computed when registered).
};

struct RunningAnimation {
	uint32_t uid = 0;
	StringName name;
	AnimationDef def;
	AnimClock clock;
	bool css_paused = false; // animation-play-state as of the last style change: script that pauses it stays paused until the property changes.
	bool cancelled = false; // Animation.cancel(): the animation stays out of effect until animation-name changes.
	bool ended = false; // animationend sent (or not needed).
	bool finish_sent = false; // The `finish` event of the Animation object (script) went out.
	Vector<KeyframeStyle> keyframes; // Sorted by offset, with implicit 0 and 1 keyframes.
	LocalVector<uint16_t> props; // Union of animated longhands.
	Vector<StringName> custom_props; // Union of animated custom properties.
	// What a tick samples, per animated longhand, built from `keyframes` when the first tick needs it (task 686, VAL-8): the keyframes
	// that declare the property in offset order, with the implicit ends. A segment names its keyframe by index (-1: the underlying
	// value), so a copy of the animation stays right. Anything that changes `keyframes` or `props` calls forget_tracks().
	struct TrackSegment {
		double offset = 0.0;
		int32_t keyframe = -1; // index into `keyframes`; -1 the underlying value (the base, or for a script animation what is under it)
	};
	struct PropertyTrack {
		uint16_t prop = 0;
		LocalVector<TrackSegment> segments;
	};
	LocalVector<PropertyTrack> tracks;
	// The same for an animated custom property (task 686, VAL-4): its segments, and for each interval between two keyframes how the two values
	// mix (a segment without a keyframe is the underlying value, which changes, so its interval keeps nothing).
	struct CustomTrack {
		StringName name;
		LocalVector<TrackSegment> segments;
		LocalVector<CustomLerpCache> lerps; // one for each interval, segments.size() - 1
	};
	LocalVector<CustomTrack> custom_tracks;
	bool tracks_valid = false;
	void forget_tracks() {
		tracks.clear();
		custom_tracks.clear();
		tracks_valid = false;
	}
	// Whether the keyframes were built from declarations that read nothing of the element's style (task 686, VAL-6): plain numbers,
	// px, deg, s, ms and % lengths, colours and keywords, and only longhands that animate in place. Then a style change that is not
	// to the @keyframes rule leaves them as they are. `rule` and `epoch` say which rule they came from.
	bool context_free = false;
	const void *rule = nullptr;
	uint32_t epoch = 0;
};

// The timing of one effect, in seconds (Web Animations 1 section 3).
struct EffectTiming {
	double delay = 0.0;
	double end_delay = 0.0;
	double iteration_start = 0.0;
	double iterations = 1.0; // INFINITY for infinite
	double duration = 0.0; // 0 for `auto`
	uint8_t direction = 0; // normal, reverse, alternate, alternate-reverse
	uint8_t fill = 0; // none, forwards, backwards, both
	EasingFunction easing; // linear for a keyframe effect unless the script says otherwise
	double active_duration() const;
	double end_time() const;
};

// What an effect shows at one local time (Web Animations 1 section 3.8).
struct EffectResult {
	enum Phase : uint8_t {
		BEFORE,
		ACTIVE,
		AFTER,
		IDLE // no local time
	};
	Phase phase = IDLE;
	bool has_progress = false; // The effect is in effect (active, or filling).
	double active_time = 0.0;
	double overall_progress = 0.0;
	double current_iteration = 0.0;
	double directed_progress = 0.0;
	double progress = 0.0; // directed progress after the effect's own easing
};
EffectResult css_effect_compute(const EffectTiming &p_timing, bool p_has_local, double p_local, bool p_backwards);
// Web Animations compositing: what add and accumulate make of an effect value on top of the underlying one, for one longhand (the value
// replaces it when the property does not add). r_out holds the underlying style on entry.
bool css_composite_property(CssProp p_prop, const ComputedStyle &p_under, const ComputedStyle &p_value, bool p_accumulate, ComputedStyle &r_out);

// A keyframe as script gave it, parsed once.
struct ScriptKeyframe {
	double offset = 0.0; // computed
	bool offset_given = false;
	bool offset_user = false; // script gave it (getKeyframes() reports null for the others)
	EasingFunction easing; // linear unless given
	String easing_text;
	int8_t composite = -1; // auto, replace, add, accumulate
	Vector<CssDeclaration> decls;
};

// An animation made from script (element.animate()): a keyframe effect on one element plus its playback state.
struct ScriptAnimation {
	uint32_t uid = 0;
	uint64_t order = 0; // creation order: the composite order among the script animations
	String id;
	AnimClock clock;
	bool idle = true; // no current time: never played, or cancelled
	bool pending = false; // a play is waiting for the next frame to give it a start time
	bool pending_pause = false; // a pause is waiting for the next frame (the animation is held already; Animation.pending says so)
	bool finish_sent = false;
	bool persisted = false;
	bool removed = false; // replaced by later animations (Animation.replaceState)
	bool keyframes_dirty = true;
	uint16_t handles = 0; // script objects that refer to it
	int8_t composite = 0; // the effect's: replace, add, accumulate
	EffectTiming timing;
	Vector<ScriptKeyframe> source;
	RunningAnimation ra; // keyframe styles, rebuilt on every style change of the element
};

struct ElementAnim {
	Vector<ScriptAnimation> scripts;
	bool had_scripts = false; // a script animation lived here: the entry goes when the last one does
	bool has_base = false; // `base` was set by a style change (a script animation can make the entry first)
	ComputedStyle base; // The cascade result, without animation values.
	// Custom properties: transitions and animations feed their values into the cascade of the element (a var() reading one
	// sees it, and so do the descendants that inherit it), so the element restyles whenever they change.
	HashMap<StringName, CssTokenList> base_custom; // The cascaded values of the properties that can animate, as of the last style change.
	HashMap<StringName, CssTokenList> custom_values; // What the animations give now.
	HashMap<StringName, CssTokenList> custom_applied; // What the element's style was last computed with.
	bool custom_restyle = false; // The next style change is only the animated custom properties moving: no transition starts from it.
	// Task 686 (VAL-4): the custom properties the element's own declarations read through var() (a bloom, as uses_customs is), as of its last
	// cascade while a custom property animated on it. An animated `--shader-*` that none of them reads, on an element with nothing below it,
	// is read by the painter alone: its tick writes the value into the style and repaints.
	uint16_t custom_var_reads = 0;
	bool custom_var_reads_valid = false;
	Vector<RunningTransition> transitions;
	Vector<RunningAnimation> animations;
	// The longhands the last anim_apply_overlay() may have written (every property of a live animation or transition, applying or
	// not), and whether all of them animate in place (css_property_animates_in_place(), no script animation, no custom property). The
	// element's style holds the overlay of the base outside this list, so the next tick may rewrite just these fields.
	LocalVector<uint16_t> applied_props;
	bool applied_in_place = false;
	bool moved = false; // a tick changed the transform since the scroll range around the element was last settled (when the animation ends)
	// Task 686 (VAL-12): the last tick found nothing running, nothing changed and nothing to follow (no script animation, no custom
	// property, no scroll or view timeline), so ticking it again can only do the same: animate() skips it. A style change of the
	// element, and every call that reaches the animations from script, take it back (anim_style_changed(), script_find_target()).
	bool settled = false;
	bool tick_changed = false; // what the last tick did changed the style (or marked the element for another style pass)
};

struct StyleEngine::Impl : public StyleTextProvider {
	Impl() = default;
	Impl(const Impl &) = delete;
	Impl &operator=(const Impl &) = delete;
	~Impl() {
		release_lazy_dom();
		drop_shared_index();
		if (rollback_cascade_ptr) {
			memdelete(rollback_cascade_ptr);
		}
		memdelete(picker_parent_style_ptr);
	}
	bool ua_enabled = true;
	Vector<StyleSheetEntry> sheets;
	uint64_t sheet_revisions_seen = 0; // css_sheet_revisions when drop_edited_sheets() last looked
	MediaEnvironment env;
	String base_path;
	bool force_full = true;

	// The user-agent sheet and the quirks sheet (the rules of Blink's quirks.css that are style, registered after the UA sheet in quirks
	// mode) are parsed once for the process and shared by every engine (style_engine.cpp: shared_ua_sheet()).
	bool quirks_mode = false;
	// In quirks mode ids and classes match without regard to case: the rule index, the ancestor filter and the sharing fingerprint
	// key them lower-cased (quirk_name()), and the invalidation sets are widened to every class or id selector.
	mutable HashMap<StringName, StringName> quirk_names;
	StringName quirk_name(const StringName &p_name) const {
		if (!quirks_mode) {
			return p_name;
		}
		const StringName *known = quirk_names.getptr(p_name);
		if (known) {
			return *known;
		}
		const StringName lower = StringName(String(p_name).to_lower());
		quirk_names.insert(p_name, lower);
		return lower;
	}
	uint64_t link_colors_signature = 0; // of the body's link and alink colours: -webkit-link reads them

	// Rule index: the rules of one origin group, bucketed by what their subject names. A view has one of its own (the author's rules)
	// and, when the user-agent sheet is on, reads a second one that every view of the process shares (UaIndex).
	struct RuleIndex {
		LocalVector<DeclSet> sets;
		LocalVector<IndexedSelector> selectors;
		// The rules with no declaration (an emptied rule, one with every declaration commented out): nothing to cascade, so they are
		// not in the buckets below, but the styles inspector lists them (get_matched_rules()). Their sets hold no declarations.
		LocalVector<DeclSet> empty_sets;
		LocalVector<IndexedSelector> empty_selectors;
		HashMap<StringName, LocalVector<int>> by_id;
		HashMap<StringName, LocalVector<int>> by_class;
		HashMap<StringName, LocalVector<int>> by_tag;
		LocalVector<int> universal;
		LocalVector<int> pseudo_selectors[PSEUDO_ELEMENT_COUNT]; // The selectors of each pseudo-element, flat: the lists below are made from them.
		// Made from `universal` and `pseudo_selectors` when the index is built or read (finalize_rule_index(), task 681), and not part of the
		// snapshot: the selectors that have no plain tag, class or id on their subject (`:is(.a, .b)`, a nested `&:hover`, `[hidden]`) are found
		// by the names their subject needs (a selector under several names is in several lists, and an element asks for it once), and the
		// pseudo-element selectors by the same names, with the pseudo-elements each list holds.
		struct KeyedList {
			LocalVector<int> list;
			uint32_t pseudo_mask = 0; // for a pseudo-element list: one bit for each PseudoElement with a selector in it
		};
		struct Keyed { // made by finalize_rule_index(): a view with no rule of its own never has one
			HashMap<StringName, KeyedList> alt_by_id;
			HashMap<StringName, KeyedList> alt_by_class;
			HashMap<StringName, KeyedList> alt_by_tag;
			HashMap<StringName, KeyedList> alt_by_attr;
			LocalVector<int> universal_rest; // `universal` less what the lists above hold: the selectors that may match any element
			HashMap<StringName, KeyedList> pe_by_id;
			HashMap<StringName, KeyedList> pe_by_class;
			HashMap<StringName, KeyedList> pe_by_tag;
			HashMap<StringName, KeyedList> pe_by_attr;
			KeyedList pe_universal;
		};
		bool finalized = false;
		LazyBox<Keyed> keyed;
		// What these rules read of an element's siblings (apply_sibling_reads()), made with `keyed`. Not worked out from the selectors by
		// each engine: the built-in sheet's index is shared by every view, and walking its selectors was a part of each view's first
		// update (task 998).
		LazyBox<SiblingReads> sibling;
		PreparedValues prepared; // what the declarations' `prepared` points into (prepare_rule_values())
		bool values_prepared = false; // prepare_rule_values() has run on this index
		void clear() {
			finalized = false;
			values_prepared = false;
			keyed.reset();
			sibling.reset();
			sets.clear(); // (before the values they point into)
			prepared.clear();
			selectors.clear();
			empty_sets.clear();
			empty_selectors.clear();
			by_id.clear();
			by_class.clear();
			by_tag.clear();
			universal.clear();
			for (int i = 0; i < PSEUDO_ELEMENT_COUNT; i++) {
				pseudo_selectors[i].clear();
			}
		}
	};
	bool index_valid = false;
	bool has_pseudo_rules[PSEUDO_ELEMENT_COUNT] = {};
	TimelineProvider *timeline_provider = nullptr;
	uint32_t style_serial = 1; // bumped whenever an update changed a style, the sheets or the environment
	uint32_t quiet_index_serial = 0; // the style_serial that set_sheets_adding_unmatched() left: while it is still the current one, the next index is made without restyling
	// Something this engine styled (or indexed) was computed from the size of the viewport or from env(): a vw or vh unit, a media query on the
	// width, the height, the aspect ratio or the orientation (css_viewport_read_count()). Once true it stays true; while false, a resize restyles nothing.
	bool viewport_dependent = false;
	// ... and the index itself (a media query, not a value that only gets checked): a resize then builds it again. While false, a
	// resize that restyles keeps the index.
	bool index_viewport_dependent = false;
	// Task 687: what a resize needs, part by part. A media query that reads the size is checked again with the new size (media_checks: its
	// prelude and what it said when the index was made); only when one of them flips is the index made again. A style that read the size
	// while it was computed says so in its slot (StylePool::Entry::reads_viewport): a resize marks the elements on those slots and restyles
	// just them. viewport_dependent stays for what could not be told apart (a read where no element's style is being computed).
	struct MediaCheck {
		CssTokenList prelude;
		bool result = false;
	};
	LocalVector<MediaCheck> media_checks;
	mutable uint32_t media_reads_of_index = 0; // the reads the media queries of the last index build made
	bool media_viewport_dependent = false; // some media query of the index reads the size
	bool has_viewport_readers = false; // some style computed since the last full restyle read the size
	bool pending_viewport_restyle = false; // the size changed: the next update() restyles the readers
	uint32_t tracked_viewport_reads = 0; // reads that ElementReadScope and an index build accounted for (ViewportReadWatch)
	uint32_t viewport_restyled_marks = 0; // elements a resize marked for restyle because their style read the size (tests)
	void mark_viewport_readers(Dom &p_dom, StyleResult &r_result);
	bool resize_selective = true; // (tests) false: a resize that reads the size restyles every element, as it did
	uint32_t index_builds = 0; // (tests)
	uint32_t whole_style_updates = 0; // updates that had to make a whole style to work an element out into (tests)
	uint32_t validation_viewport_reads = 0; // reads add_style_rule() made only to check a value, which the index does not hold
	bool viewport_height_dependent = false; // ... from the viewport's height (css_viewport_height_read_count()): HtmlView then gives no content minimum height
	uint32_t hit_stamp = 1; // bumped when a style gains or loses what hit testing prunes by (ComputedStyle::hit_special())
	uint32_t computed_stamp = 1; // bumped whenever a computed style may have changed: an update that changed one, and any frame of animation
	bool has_ancestor_deps = false;
	bool has_structural_from_end = false; // A structural pseudo-class that counts from the end (:nth-last-child, :last-of-type, :only-of-type): a child added or taken at the end restyles every sibling.
	bool has_structural_nonsubject = false; // ... that a selector reads through a combinator or an argument: descendants of restyled siblings restyle too.
	// @layer, @scope, @starting-style (see DeclSet).
	LocalVector<LayerNode> layer_nodes; // 0: the root, i.e. unlayered.
	LocalVector<uint8_t> layer_rank; // Per node: 255 unlayered, 1..254 layers in cascade order (later wins), 0 left for presentational hints.
	int current_layer = 0;
	StringName current_confine; // the confine_tag of the sheet being registered
	HashMap<StringName, Vector<StringName>> confine_groups; // "#mod" -> its component tags (StyleSheetEntry::confine_tags)
	int layer_base(int p_parent); // p_parent, or for a confined sheet's outermost layers the namespace its names live in
	int anonymous_layers = 0;
	LocalVector<ScopeInfo> scopes;
	LocalVector<int> scope_stack;
	int starting_depth = 0;
	bool has_starting_rules = false;
	bool has_author_starting_rules = false; // @starting-style in a sheet that is not the built-in one (which has them for the media controls' parts only)
	int layer_find_or_add(int p_parent, const StringName &p_name);
	int layer_path(int p_parent, const String &p_dotted);
	void compute_layer_ranks();
	bool scoped_match(const Dom &p_dom, NodeId p_node, const Selector &p_selector, const DeclSet &p_set, uint32_t &r_distance) const;
	HashSet<uint64_t> styled_once; // (generation << 32 | id) of the elements that were styled before: only the first style starts from @starting-style.
	bool has_attr_function = false; // attr() in a declaration of an element (not pseudo-element) rule: its computed style reads the element's attributes.
	// sibling-index() and sibling-count(): the walk of one parent's children asks for each in turn, so the answer for the next child is the
	// last one plus one (a list of 1,000 cells would count 500,000 siblings otherwise). Good for one version of one Dom.
	struct TreeCountMemo {
		const Dom *dom = nullptr;
		uint64_t version = 0;
		NodeId parent = INVALID_NODE;
		int count = -1; // the elements of the parent, -1 when not counted yet
		NodeId last = INVALID_NODE; // the element the last index was asked for ...
		int last_index = 0; // ... and the index it got
	} tree_memo;
	bool important_props[CSS_PROP_COUNT] = {}; // longhands a style rule declares `!important` somewhere: an inline value may not be what wins
	bool important_logical = false; // and a logical one, which stands for several
	bool has_inherit_keyword = false; // `inherit` on a property that does not inherit, other than the ones below: a child reads its parent's computed value.
	// ... on one of the few the user-agent sheet uses it on (table cells' vertical-align, a select's text-overflow, overflow, scrollbar-width):
	// a child recomputes only when its parent's value of one of them changed (inherit_props_differ()), not whenever its parent's style did.
	uint8_t inherit_known = 0;
	enum : uint8_t {
		INHERIT_VERTICAL_ALIGN = 1,
		INHERIT_TEXT_OVERFLOW = 2,
		INHERIT_OVERFLOW = 4,
		INHERIT_SCROLLBAR_WIDTH = 8,
		INHERIT_SCROLLBAR_COLOR = 16,
	};
	bool inherit_props_differ(const ComputedStyle &p_old, const ComputedStyle &p_new) const;

	// Container queries. Rules inside @container carry their conditions (DeclSet::container_conds); a condition is evaluated
	// against the size layout reported for the element's nearest ancestor query container (set_container_size()), so style
	// depends on layout, and a size change restyles the container's subtree only when it could change the result.
	LocalVector<ContainerCondition> container_conditions;
	LocalVector<int> container_stack; // While rebuild_index() walks nested @container rules.
	bool view_transition_navigation = false; // @view-transition { navigation: auto }
	Vector<String> view_transition_types; // @view-transition { types: ... }
	bool has_container_rules = false;
	bool has_container_pseudo_rules = false; // A pseudo-element rule inside @container: it queries its own originating element.
	bool has_cq_units = false; // Some declaration uses cqw, cqh, cqi, cqb, cqmin or cqmax.
	bool custom_cq = false; // ... in a custom property, which var() may carry anywhere.
	HashMap<NodeId, ContainerInfo> containers;
	// The first size of a container restyles what the first pass styled without it: that is a correction before anything was
	// shown, not a style change, so the next update() starts no transitions.
	bool initial_container_restyle = false;
	uint64_t walk_children = 0; // children update()'s walk read, for tests.
	StyleEngine::CustomCounts custom_counts; // task 684
	bool shared_custom_slots = true; // task 684: tests turn it off for the control
	bool chained_custom_maps = true; // task 771: a map holds what it adds over its parent's, not a copy of it (tests turn it off for the control)
	bool skip_custom_subtrees = true; // task 771: the walk leaves out the elements below one that read none of what changed (tests turn it off for the control)
	// What the elements below each element read of the custom properties (NodeId -> bloom of the style's uses_customs, CUSTOMS_ANY when one declares
	// custom properties, has a pseudo-element or is animating one), the elements' own included. Only ever grows until the next full restyle,
	// so it can say "may read" and never "reads none" wrongly; each element the walk visits adds its own and its subtree's to its ancestors'.
	LocalVector<uint16_t> customs_subtree;
	struct CustomChangesMemo { // what custom_map_changes() answered for the last pair of parent maps (the elements of a card list ask it once each)
		Ref<CustomPropertyMap> from;
		Ref<CustomPropertyMap> to;
		uint16_t bloom = 0;
	} custom_changes_memo;
	struct CustomsMove {
		Ref<CustomPropertyMap> map;
		int32_t to;
		uint32_t klass;
	};
	HashMap<int32_t, LocalVector<CustomsMove>> customs_moves; // one update's (or one settle_custom_maps()'s)
	int32_t inherit_customs(Dom &p_dom, StyleResult &r_result, NodeId p_node, int32_t p_slot, const Ref<CustomPropertyMap> &p_map);
	const ComputedStyle *customs_authority(const Dom &p_dom, const StyleResult &p_result, NodeId p_node, const ComputedStyle *p_style) const;
	bool customs_subtree_valid = false; // customs_subtree has been kept since a full restyle
	uint64_t custom_subtrees_skipped = 0;
	uint64_t custom_stale_fixed = 0;
	uint64_t restyled_elements = 0; // update() recomputed this many element styles, for tests.
	struct MatchScratch { // made by the first cascade: a view that has not been styled has none
		StyleEngine::MatchStats stats; // work counters of each_match(), for tests (task 681)
	};
	LazyBox<MatchScratch> match_scratch;
	static void finalize_rule_index(RuleIndex &r_index, bool p_quirks); // makes the keyed lists of an index that was built or read
	uint32_t pseudo_candidates_mask(const Dom &p_dom, NodeId p_node) const; // the pseudo-elements an element can have a rule for: one bit each
	// What the rules read of an element's place among its siblings (Dom::set_sibling_reads()): made from the indexes when they are built,
	// given to the Dom at the next update().
	LazyBox<SiblingReads> sibling_reads; // made when a rule is read
	uint64_t sibling_reads_serial = 0;
	bool sibling_reads_valid = false;
	void apply_sibling_reads(Dom &p_dom);
	bool brute_force_matching = false; // tests: each_match() tries every selector of both indexes (the oracle for the buckets)
	bool prepared_values_enabled = true; // tests: false parses every declaration for every element
	bool visit_every_longhand = false; // tests: compute_style() looks at all 361 longhands for each element
	uint64_t compute_visits = 0;
	// A page of fewer elements than this does not type its own rules' values: a bank is a style of 5.7 KB and a small view would pay more
	// for it than it saves (the heap tests of an empty and of a one element view). The shared user-agent index is always typed.
	uint32_t prepare_min_elements = 256;
	uint32_t prepare_hint = 0; // the element count of the page being styled, for the index built in ensure_index()
	static void prepare_rule_values(RuleIndex &r_index, bool p_quirks); // types the context free declarations of an index (finalize_rule_index())
	static void prepare_ua_values(bool p_quirks); // types the shared user-agent index, once, when the first page large enough to pay for it asks
	uint64_t patched_elements = 0; // and wrote this many of them in place, without a cascade (patch_inline()).
	bool suppress_transitions = false;
	// A full restyle starts again with no styles, but a transition starts from the style of before: the old pool is kept until the pass
	// ends, and prev_index[node] is the slot an element had in it (-1: none).
	StylePool prev_pool;
	LocalVector<int32_t> prev_index;
	const ContainerInfo *find_container(const Dom &p_dom, NodeId p_start, const StringName &p_name, uint8_t p_axes) const;
	bool container_conditions_match(const Dom &p_dom, NodeId p_node, PseudoElement p_pseudo, const DeclSet &p_set) const;
	bool container_condition_matches(const ContainerCondition &p_cond, const ContainerInfo &p_info, float p_width, float p_height) const;
	bool mark_container_restyle(Dom &p_dom, NodeId p_node, bool p_first);
	bool note_container(NodeId p_node, const ComputedStyle &p_style); // True when the element's container-ness changed.
	void resolve_cq_context(StyleContext &r_ctx, const Dom *p_dom, NodeId p_node, bool p_inclusive) const;
	bool cascade_uses_cq(const CascadeResult &p_cascade) const;

	// Selector invalidation (rebuild_index builds it): for each class/id/attribute/state that appears in a selector other
	// than in the subject's own compound, whether a change of it can alter the match of a descendant and/or of a following
	// sibling. A change nobody lists restyles only the element itself.
	enum : uint8_t {
		INV_DESCENDANTS = 1,
		INV_SIBLINGS = 2,
		INV_SIBLING_DESCENDANTS = 4, // (keyed entries only) the subject can be below a following sibling
		INV_PREVIOUS = 8, // the elements before it: a :nth-last-child(n of S) counts the matches of S after its element
	};
	// A name that a selector reads from an element that is not its subject, with what the subject is: a change of the name on an element
	// restyles the elements below it, after it, or below what is after it (flags) that are the subject's id, class or tag, instead of every
	// one of them (Blink's invalidation sets). The names whose subject has none of the three are in the flag maps above, which restyle all.
	struct InvKey {
		SimpleSelectorType type = SEL_UNIVERSAL;
		StringName name; // lower-cased in quirks mode
		uint8_t flags = 0;
	};
	// What a selector reads of the element that is its subject: the states and attribute names it names there, with the id, class or tag the
	// subject requires (SEL_UNIVERSAL: none, any element). A state flip or an attribute write on an element none of these can match restyles
	// nothing of that element (the rules that read it from further up are the invalidation sets').
	struct ReadKey {
		SimpleSelectorType type = SEL_UNIVERSAL;
		StringName name;
		uint32_t bits = 0; // the state bits (states only)
	};
	struct StyleReads {
		HashMap<StringName, LocalVector<ReadKey>> attrs;
		LocalVector<ReadKey> states;
		void clear() {
			attrs.clear();
			states.clear();
		}
	};
	bool inv_key_matches(const Node &p_node, SimpleSelectorType p_type, const StringName &p_name) const;
	bool style_read_by_change(const Dom &p_dom, const StyleInvalidation &p_entry) const;
	void apply_inv_keys(Dom &p_dom, NodeId p_node, const LocalVector<InvKey> &p_keys);
	uint8_t inv_class_union = 0; // every flag of inv_class (and of inv_id), for a document that matches names without regard to case
	uint8_t inv_id_union = 0;
	uint8_t inv_class_any = 0, inv_id_any = 0, inv_attr_any = 0;
	uint32_t inv_state_descendants = 0, inv_state_siblings = 0;
	// A state pseudo-class (:hover, :focus...) on a compound that is not a selector's subject (`.slot:hover .tooltip`),
	// indexed by what it can reach, like Blink's invalidation sets: a state change on E only restyles the descendants
	// and following siblings that the selector's subject can be (its id, class or tag), and only when E matches the
	// compound the state sits on. A state inside :is()/:not() arguments keeps using inv_state_descendants/siblings.
	struct StateInvalidationSet {
		uint32_t bits = 0; // The ElementState bits of the compound's state pseudo-classes.
		uint8_t flags = 0; // INV_DESCENDANTS / INV_SIBLINGS.
		bool compound_empty = true; // Nothing but state pseudo-classes: every element matches.
		SimpleSelectorType key_type = SEL_UNIVERSAL; // The subject's id, class or tag; SEL_UNIVERSAL: none, the whole subtree.
		StringName key_name;
		Selector compound; // The compound without its state pseudo-classes, as a selector of its own.
	};
	void register_invalidation(const Selector &p_selector);
	// :has(): a change inside an element (a class, id, attribute or state change, an insertion or a removal) can change what an
	// ancestor, or an earlier sibling of it or of an ancestor, matches. Each :has() in a selector is an entry: its relative
	// selectors with the features each compound reads, what the anchor's result change restyles besides the anchor, and the key
	// (id, class or tag) the anchor's own compound requires. A change at E is taken for each compound that reads what changed and
	// walked backwards through the combinators to the elements that can be the anchor (as Blink's invalidation sets), so a class
	// on a card's child restyles that card and not the cards before it.
	struct HasCompound {
		HashSet<StringName> classes, ids, attrs;
		uint32_t state_bits = 0;
		bool any_class = false; // [class] or similar: any class change.
		bool any_id = false;
		bool any_attr = false; // A pseudo-class derived from attributes (:checked, :disabled, :placeholder-shown ...).
		bool wide = false; // Reads other elements than its own (:is(.a .b), :nth-child(of S)): a change anywhere near can matter.
		uint8_t combinator = 0; // Combinator to the element before it (the anchor, for the first compound).
	};
	struct HasRelative {
		LocalVector<HasCompound> compounds;
	};
	struct HasEntry {
		uint8_t flags = 0; // INV_DESCENDANTS / INV_SIBLINGS: what a changed result restyles of the anchor's surroundings.
		bool wide = false;
		bool sibling_args = false;
		SimpleSelectorType key_type = SEL_UNIVERSAL; // The anchor compound's id, class or tag; SEL_UNIVERSAL: any element.
		StringName key_name;
		LocalVector<HasRelative> relatives;
	};
	bool has_has_selectors = false;
	// What the :has() invalidation of one apply_invalidations() pass has found already: (stage of a relative selector, element) for an
	// element the stage reached (and carried on through the later stages and the marking), and (relative selector, parent) for a child
	// list change of a parent whose children it has taken. Without them a list of n siblings with n changes costs n * n.
	struct HasKey {
		uint64_t stage = 0;
		uint32_t node = 0;
		uint32_t hash() const { return hash_murmur3_one_64(stage, hash_murmur3_one_32(node)); }
		bool operator==(const HasKey &p_other) const { return stage == p_other.stage && node == p_other.node; }
	};
	HashSet<HasKey> has_produced;
	HashSet<HasKey> has_tree_done;
	void register_has_selector(const Selector &p_selector, uint8_t p_outer_flags);
	void apply_has_invalidation(Dom &p_dom, const StyleInvalidation &p_entry);
	void mark_has_anchor(Dom &p_dom, NodeId p_anchor, const HasEntry &p_entry);
	void register_invalidation_simple(const SimpleSelector &p_simple, uint8_t p_flags, bool p_state_indexed = false, const InvKey *p_key = nullptr);
	void register_invalidation_all(const Selector &p_selector, uint8_t p_flags, const InvKey *p_key = nullptr, bool p_state_indexed = false);
	uint8_t invalidation_flags(const StyleInvalidation &p_entry) const;
	void apply_invalidations(Dom &p_dom);
	bool inherited_differs(const ComputedStyle &p_old, const ComputedStyle &p_new, bool *r_only_custom = nullptr);
	// (probe_a, probe_b, expand_scratch, expand_scratch_part and anim_old_values are style_scratch()'s)
	uint32_t next_seq = 1;
	HashMap<StringName, const CssRule *> keyframes;
	uint32_t keyframes_epoch = 1; // changes whenever the set of @keyframes rules does (RunningAnimation::epoch)
	uint32_t registered_epoch = 1; // changes whenever the registered custom properties do (CustomLerpCache::epoch)
	HashMap<StringName, const CssRule *> position_try; // @position-try rules by name, the last one wins
	CounterStyles counter_styles; // The author's @counter-style rules (the predefined styles sit behind them).
	Vector<const CssRule *> font_faces;
	HashMap<StringName, RegisteredProperty> registered;
	HashMap<StringName, RegisteredProperty> script_registered; // Registered from script (CSS.registerProperty): they outlast a stylesheet change and win over @property.
	HashMap<StringName, CssTokenList> inject_base; // compute_style(): the cascaded values animated custom properties replaced.

	// Inline style cache.
	struct InlineEntry {
		String source;
		String made; // `source` as write_number_in_place() last made it, while they are the same string: the value of the last declaration is at made_value
		int made_value = 0;
		DeclSet set;
		Vector<CssDeclaration> declarations;
		LocalVector<uint16_t> won; // longhands the attribute won in the element's last cascade, where an `!important` rule could have beaten it
		LocalVector<uint16_t> patched; // longhands written since the last update that go into the style without a cascade (Node::style_inline_only)
	};
	HashMap<NodeId, InlineEntry> inline_cache;
	bool font_readers_seen = false; // a style was worked out from a font's own measures (ComputedStyle::reads_font_metrics)
	// Typed writes leave a node's style attribute text unmade (Node::style_text_lazy): the entry above is what the attribute says until it is read.
	Dom *lazy_dom = nullptr; // the Dom whose nodes may be that way (its style text provider is this)
	String style_text_for(NodeId p_node) override;
	void dom_gone(Dom *p_dom) override;
	void flush_lazy_style_text(); // every such node's text is made (the cache is about to be emptied)
	void release_lazy_dom();
	bool inline_entry_current(const Dom &p_dom, NodeId p_node, const InlineEntry &p_entry) const;
	static bool write_number_in_place(InlineEntry &r_entry, const String &p_attribute, const StringName &p_property, const String &p_value, bool &r_changed);
	void begin_inline_write(const Dom &p_dom, NodeId p_node, bool &r_only);
	void end_inline_write(Dom &p_dom, NodeId p_node, bool p_only, const CssDeclaration &p_decl);
	bool patched_width_only = false; // whether the last patch_inline() that worked wrote `width` alone
	bool patched_grow_only = false; // whether it wrote `flex-grow` alone
	bool patched_moved_only = false; // whether it wrote `transform` alone (Dom::mark_paint_moved())
	bool patch_inline(Dom &p_dom, NodeId p_node, const ComputedStyle *p_parent, StyleResult &r_result, uint8_t &r_diff);
	// Presentational hints, interned by their declaration text so elements with the same attributes share one set (and
	// so a style-sharing hit). Emptied with the rule index: winners point into it.
	HashMap<String, DeclSet> hint_cache;

	// Style sharing (perf): elements whose cascade picked the same declarations and whose parents have the same computed
	// style get the same computed style, so it is computed once. A style's class id names what it was computed from (the
	// winning declarations and the parent's class id); styles that were not computed from a shareable cascade (a
	// `style` attribute a script writes to, animation, the root) get an id of their own. The class, the font-size keyword and whether the cascade read custom
	// properties are kept per slot of the pool (StylePool::Entry), where the donor is: an element that finds an entry takes that slot.
	struct SharedStyle {
		int32_t slot = -1; // a donor of the result's pool (StylePool::is_donor_for(slot, key))
		uint64_t epoch = 0; // of that pool
		uint64_t stamp = 0; // share_tick when it was made or last handed out: the oldest go first when the table is full
	};
	HashMap<uint64_t, SharedStyle> shared_styles;
	uint64_t share_tick = 0; // counts the entries made and hits of both sharing tables
	// A table that has grown past its bound lets go of the entries whose donor is gone, then the oldest, down to three quarters of the bound
	// (never the whole table: the entries elements are using are the youngest). The bounds follow the page: a donor kept is a style kept.
	static uint32_t shared_styles_bound(uint32_t p_nodes) { return p_nodes + 64; }
	static uint32_t element_shares_bound(uint32_t p_nodes) { return 2 * p_nodes + 128; }
	void trim_shared_styles(StylePool &r_pool, uint32_t p_nodes);
	void trim_element_shares(const StylePool &r_pool, uint32_t p_nodes);
	bool shared_style_alive(const StylePool &r_pool, uint64_t p_key) const;
	// Keys of styles with a `style` attribute in them that one element had: the second one with the same key is made the donor. Most
	// such styles are of one element only (a `left` written per item), and a donor would keep a style nobody else asks for.
	HashSet<uint64_t> inline_share_seen;
	// The table was emptied outside update(): its donors are let go of at the next update() (when the pool is still of that epoch).
	LocalVector<SharedStyle> pending_donor_drops;
	bool pooling_enabled = true; // false: every element has a slot of its own (the tests compare)
	void forget_shared_styles(); // empties the table; its donors are let go of at the next update()
	uint32_t next_style_class = 1;
	uint64_t cascade_signature(const CascadeResult &p_cascade, uint64_t p_inline_hash) const;
	bool has_any_pseudo_rules() const {
		for (int i = 0; i < PSEUDO_ELEMENT_SCROLLBAR; i++) { // the scrollbar parts are styled on demand, not by the update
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
	// (There is no cap on the leaves: an element's fingerprint holds the indexes of the leaves it matches, which are few.)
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
		uint32_t state = 0;
		bool is_root = false;
		uint32_t hints = 0; // The presentational hints the element's attributes (and a table's or body's above it) ask for: an id of their text, 0 for none.
		LocalVector<uint32_t> sig; // The leaves the element matches (indexes into the index's fp_leaves), ascending.
	};
	bool sharing_enabled = true;
	bool fp_ok = true; // false: element sharing is off (the leaves could not be made), the cascade-signature sharing still works.
	uint32_t fp_state_mask = 0;
	FpNode fp_tmp;
	LocalVector<FpNode> fp_nodes; // Index 0: the document.
	HashMap<uint64_t, uint32_t> fp_head;
	HashMap<String, uint32_t> fp_hint_ids;
	struct ElementShare {
		uint64_t share_key = 0; // Into shared_styles.
		float root_font_size = 0.0f;
		uint8_t parent_kw = 0;
		bool sibling_dependent = false;
		uint64_t stamp = 0; // share_tick, as in SharedStyle
	};
	// The options of a customizable select inherit from its ::picker(select), a part that is no ancestor of theirs in the DOM: the style of
	// that part, made once for the options that follow, is the parent style they are cascaded under (style_engine.cpp, update()).
	NodeId picker_parent_select = INVALID_NODE;
	uint32_t picker_parent_class = 0;
	bool picker_parent_used = false; // the picker is base-select: the options inherit from it
	ComputedStyle *picker_parent_style_ptr = nullptr; // made with the first picker that is base-select (a view without one never has it)
	ComputedStyle &picker_parent_style_ref() {
		if (!picker_parent_style_ptr) {
			picker_parent_style_ptr = memnew(ComputedStyle);
		}
		return *picker_parent_style_ptr;
	}
	int picker_parent_kw = 3;
	HashMap<uint64_t, ElementShare> element_shares; // (fingerprint id << 32 | parent style class) -> the donor's share_key.
	StyleEngine::SharingStats sharing_stats;
	void fp_collect_selector(const Selector &p_selector);
	void fp_add_quirk_link_leaf();
	void fp_add_leaf(const SimpleSelector &p_simple, const CompoundSelector &p_compound);
	void fp_reset();
	void fp_reset_tables();
	uint32_t fp_node_for(const Dom &p_dom, NodeId p_node, uint32_t p_parent_fp);

	// Animation.
	HashMap<NodeId, ElementAnim> anims;
	// Drops what is kept for elements that were destroyed. Before anything is looked up for an element that may have taken an old one's id.
	void forget_destroyed(Dom &p_dom);
	bool animate_in_place = true; // StyleEngine::set_animate_in_place()
	StyleEngine::AnimationTickStats anim_stats;
	LocalVector<uint16_t> anim_props; // Scratch of anim_update_in_place().
	int32_t max_animations = 0; // Elements animating at once (dom/html_limits.h); 0: no limit.
	bool warned_animations = false;
	Vector<StyleEvent> events;
	Vector<StyleEvent> anim_events; // finish, cancel and remove of Animation objects (uid set)
	double now = 0.0;
	// reset_motion() (task 625): the elements whose style the next update() forgets, so that their next style is a first one.
	LocalVector<NodeId> first_style_pending;
	void drop_first_style_pending(Dom &p_dom, StyleResult &r_result);

	// Scratch: the cascade of the element being styled, leased from the thread's pool by update() and compute_part_style() for as long as they run
	// (an engine at rest holds none: 17 KB).
	CascadeResult *cascade_ptr = nullptr;
	struct CascadeLease {
		Impl &impl;
		const bool owns;
		explicit CascadeLease(Impl &p_impl) :
				impl(p_impl), owns(p_impl.cascade_ptr == nullptr) {
			if (owns) {
				impl.cascade_ptr = cascade_scratch_take();
			}
		}
		~CascadeLease() {
			if (owns) {
				cascade_scratch_give(impl.cascade_ptr);
				impl.cascade_ptr = nullptr;
			}
		}
	};
	// One more cascade, 18 KB (the winners of every longhand, twice), that a page seldom needs: made with the first `revert-layer`, not with
	// every view (task 526). The one with the @starting-style rules is leased from the thread's pool (task 923): the built-in sheet has such
	// rules, so every view would keep one.
	CascadeResult *rollback_cascade_ptr = nullptr; // `revert-layer`: the cascade of one element and property without the layers it rolls back (compute_style)
	CascadeResult &rollback_cascade() {
		if (!rollback_cascade_ptr) {
			rollback_cascade_ptr = memnew(CascadeResult);
		}
		return *rollback_cascade_ptr;
	}
	int revert_cap_prop = -1; // while it is collected: the property, and the layer key from which declarations are left out
	uint32_t revert_cap_key = 0;
	AncestorFilter filter;

	// ---- index (style_engine.cpp) ----
	// The user-agent sheet (and in quirks mode the quirks sheet) indexed once for the process, per quirks flag: its rules expanded,
	// bucketed and fingerprinted, and what registering them leaves in the tables below (flags, invalidation sets, sharing leaves).
	// Immutable once built, so every view reads it without a lock and none pays for it again (style_engine.cpp, build_ua_index()).
	// The sheet holds no @layer, @scope, @container, @keyframes, @media, @property or other at-rule that needs the view (only one
	// @starting-style), so nothing in it depends on the view's environment; build_ua_index() refuses to share a sheet that ever does.
	struct UaIndex {
		RuleIndex rules;
		bool has_pseudo_rules[PSEUDO_ELEMENT_COUNT] = {};
		bool has_ancestor_deps = false;
		bool has_structural_from_end = false;
		bool has_structural_nonsubject = false;
		bool important_props[CSS_PROP_COUNT] = {};
		bool important_logical = false;
		bool has_inherit_keyword = false;
		uint8_t inherit_known = 0;
		bool has_attr_function = false;
		bool has_starting_rules = false;
		bool has_author_starting_rules = false;
		bool has_cq_units = false;
		bool custom_cq = false;
		uint32_t next_seq = 0;
		// Style sharing leaves and the keys they are looked up by (their numbers stay: the author's leaves are added after them).
		bool fp_ok = true;
		HashSet<StringName> fp_classes;
		HashSet<StringName> fp_ids;
		uint32_t fp_state_mask = 0;
		LocalVector<FpLeaf> fp_leaves;
		HashMap<String, int> fp_leaf_index;
		HashMap<StringName, LocalVector<int>> fp_leaves_by_tag;
		LocalVector<int> fp_leaves_any;
		HashMap<StringName, LocalVector<int>> fp_leaves_by_attribute;
		// Selector invalidation.
		HashMap<StringName, uint8_t> inv_class;
		HashMap<StringName, uint8_t> inv_id;
		HashMap<StringName, uint8_t> inv_attr;
		uint8_t inv_class_any = 0, inv_id_any = 0, inv_attr_any = 0;
		uint8_t inv_class_union = 0, inv_id_union = 0;
		uint32_t inv_state_descendants = 0, inv_state_siblings = 0;
		LocalVector<StateInvalidationSet> state_sets;
		LocalVector<HasEntry> has_entries;
		bool has_has_selectors = false;
		StyleReads reads; // what its selectors read of their subjects: made from `rules` when the index is shared (shared_ua_index()), not part of the snapshot
	};
	// The tables a view reads to find the rules that match an element, to decide whether two elements can share a style and to know what a
	// change restyles: the author's rule index and the sharing leaves and invalidation sets of every sheet (the user-agent sheet's too).
	// A view's own while it builds them, and for good when its sheets cannot be shared; otherwise the shared ones (SharedIndex) are read
	// and these stay empty. Everything that runs after the index is built reads them through tix().
	struct IndexTables {
		RuleIndex rules; // the author's sheets (and the user-agent sheets when they are not shared)
		HashSet<StringName> fp_classes;
		HashSet<StringName> fp_ids;
		LocalVector<FpLeaf> fp_leaves;
		HashMap<String, int> fp_leaf_index; // Deduplicates leaves while indexing.
		HashMap<StringName, LocalVector<int>> fp_leaves_by_tag;
		LocalVector<int> fp_leaves_any; // Not attribute selectors.
		HashMap<StringName, LocalVector<int>> fp_leaves_by_attribute; // Attribute selectors by attribute name: absent, they are all false.
		HashMap<StringName, uint8_t> inv_class;
		HashMap<StringName, uint8_t> inv_id;
		HashMap<StringName, uint8_t> inv_attr;
		HashMap<StringName, LocalVector<InvKey>> inv_class_keys; // the same names, with what their subject is (see InvKey)
		HashMap<StringName, LocalVector<InvKey>> inv_id_keys;
		HashMap<StringName, LocalVector<InvKey>> inv_attr_keys;
		StyleReads reads;
		LocalVector<StateInvalidationSet> state_sets;
		LocalVector<HasEntry> has_entries;
		void clear() {
			inv_class_keys.clear();
			inv_id_keys.clear();
			inv_attr_keys.clear();
			reads.clear();
			rules.clear();
			fp_classes.clear();
			fp_ids.clear();
			fp_leaves.clear();
			fp_leaf_index.clear();
			fp_leaves_by_tag.clear();
			fp_leaves_any.clear();
			fp_leaves_by_attribute.clear();
			inv_class.clear();
			inv_id.clear();
			inv_attr.clear();
			state_sets.clear();
			has_entries.clear();
		}
	};
	IndexTables ix;

	// The index of a set of style sheets that are files or shared texts, made once and read by every view that has the same ones (keyed by the sheets,
	// their revision, their path, their origin and the mode the index was made for), so a second view of a page takes it instead of
	// registering the same rules again. Immutable once published; views hold it by reference count, the cache holds one too. Made only
	// when nothing in it depends on the view or its environment: no @media, @import condition or @layer, @scope, @container,
	// @counter-style or view transition rule, and no rule that reads the viewport, as for the user-agent index (UaIndex). A sheet that
	// changes gets a new revision, so its index is made again, and a sheet that goes takes its indexes out of the cache with it.
	struct SharedIndex {
		struct KeySheet {
			const CssStyleSheetData *sheet = nullptr;
			uint64_t revision = 0;
			String path;
			CascadeOrigin origin = ORIGIN_AUTHOR;
		};
		SafeNumeric<uint32_t> refs;
		LocalVector<KeySheet> key;
		bool quirks = false;
		bool ua_enabled = true;
		String base_path; // shared_index_base_path() of the views that may take it
		const UaIndex *ua = nullptr;
		IndexTables tables; // the user-agent tables (when the user-agent index is shared) with the author's added, as a view that built them has them
		bool has_pseudo_rules[PSEUDO_ELEMENT_COUNT] = {};
		bool has_ancestor_deps = false;
		bool has_structural_from_end = false;
		bool has_structural_nonsubject = false;
		bool important_props[CSS_PROP_COUNT] = {};
		bool important_logical = false;
		bool has_inherit_keyword = false;
		uint8_t inherit_known = 0;
		bool has_attr_function = false;
		bool has_starting_rules = false;
		bool has_author_starting_rules = false;
		bool has_cq_units = false;
		bool custom_cq = false;
		uint32_t next_seq = 0;
		bool fp_ok = true;
		uint32_t fp_state_mask = 0;
		uint8_t inv_class_any = 0, inv_id_any = 0, inv_attr_any = 0;
		uint8_t inv_class_union = 0, inv_id_union = 0;
		uint32_t inv_state_descendants = 0, inv_state_siblings = 0;
		bool has_has_selectors = false;
		HashMap<StringName, const CssRule *> keyframes;
		HashMap<StringName, const CssRule *> position_try;
		Vector<const CssRule *> font_faces;
		HashMap<StringName, RegisteredProperty> registered; // the @property rules, without the ones script registered
	};
	SharedIndex *shared_index = nullptr; // held (one reference) while this view reads it
	bool share_author_index = true; // Tests: false makes every view register its own sheets, as before they were shared.
	bool index_saw_media = false; // The sheets walked had an @media rule (what the index holds depends on the environment).
	const IndexTables &tix() const { return shared_index ? shared_index->tables : ix; }
	static void release_shared_index(SharedIndex *p_index);
	bool author_index_cacheable() const;
	String shared_index_base_path() const;
	bool adopt_cached_index();
	void publish_index();
	void drop_shared_index();

	// The shared index of this view (null: the user-agent sheet is off, or it is registered into `index` like an author sheet).
	const UaIndex *ua_index = nullptr;
	// Tests: false registers the user-agent sheet into this view's own index, as every view did before the index was shared.
	bool share_ua_index = true;
	// Tests: false makes update() descend into display: none subtrees and store their styles, as before task 400.
	bool skip_hidden_subtrees = true;
	// Set while build_ua_index() registers the user-agent sheet: its declarations resolve url() against nothing the view owns.
	bool building_ua_index = false;
	static const UaIndex *shared_ua_index(bool p_quirks);
	static UaIndex *build_ua_index(bool p_quirks);
	// The index of the sheets given, made by registering them (the sheet of quirks mode is null for the standard index).
	static UaIndex *build_ua_index_of(bool p_quirks, const CssStyleSheetData *p_sheet, const CssStyleSheetData *p_quirks_sheet);
	// What fp_add_leaf() keys a leaf by, and the simple selector of the `:link` leaf quirks mode adds (ua_snapshot.cpp makes both again).
	static String fp_leaf_key(const SimpleSelector &p_simple, const FpLeaf &p_leaf);
	static const SimpleSelector &quirk_link_simple();
	void adopt_ua_index(const UaIndex &p_index);

	void ensure_index();
	// Drops the entries whose sheet was parsed again since set_sheets() (and those with `@import` rules, which point into sheets that
	// may be the edited one), so the index never reads rules that were freed. The view sets the sheets again at its next update.
	void drop_edited_sheets();
	static void collect_rule_sibling_reads(const RuleIndex &p_rules, bool p_quirks, SiblingReads &r_reads);
	void rebuild_index();
	void register_sheet(const CssStyleSheetData *p_sheet, CascadeOrigin p_origin, bool p_in_layer, const String &p_layer, const Vector<String> *p_declare, const Vector<const CssRule *> *p_imports = nullptr);
	bool import_conditions_match(const CssRule &p_import) const;
	bool media_matches(const CssTokenList &p_prelude) const; // css_media_query_matches() against the environment, kept when it reads the size
	void walk_rule(const CssStyleSheetData *p_sheet, int p_rule, CascadeOrigin p_origin, int p_depth);
	enum RegistrationError {
		REG_OK,
		REG_BAD_SYNTAX, // The syntax is not a valid custom property syntax.
		REG_NO_INITIAL, // A typed syntax needs an initial value.
		REG_BAD_INITIAL, // The initial value does not parse for the syntax.
		REG_NOT_INDEPENDENT, // The initial value depends on its context (em, var(), ...).
	};
	// Checks a registration (an @property rule's descriptors, or the arguments of registerProperty) and builds it.
	RegistrationError make_registration(const String &p_syntax, bool p_inherits, bool p_has_initial, const CssTokenList &p_initial, RegisteredProperty &r_out);
	bool load_shared_expansion(const CssStyleSheetData *p_sheet, int p_rule, LocalVector<ExpandedDecl> &r_out);
	void store_shared_expansion(const CssStyleSheetData *p_sheet, int p_rule, const LocalVector<ExpandedDecl> &p_decls, uint32_t p_seq_start, bool p_has_cq_units, bool p_custom_cq);
	void add_style_rule(const CssStyleSheetData *p_sheet, int p_rule, CascadeOrigin p_origin);
	// p_validated: the caller has run css_declaration_is_valid() on it, so a longhand is not applied to a scratch style again.
	void expand_declaration(const CssDeclaration &p_decl, int p_index, const String *p_base, LocalVector<ExpandedDecl> &r_out, bool p_validated = false);
	const DeclSet *get_hint_set(const Dom &p_dom, NodeId p_node);
	// The text of the presentational hints of an element, made once for the fingerprint and again for the cascade (the Dom is not changed
	// between the two: its version says so).
	mutable const Dom *hint_memo_dom = nullptr;
	mutable NodeId hint_memo_node = INVALID_NODE;
	mutable uint64_t hint_memo_version = 0;
	mutable String hint_memo_text;
	const String &hints_text(const Dom &p_dom, NodeId p_node) const;
	const DeclSet *get_inline_set(const Dom &p_dom, NodeId p_node);

	// ---- cascade (style_engine.cpp) ----
	// p_starting: also the rules of @starting-style (the style an element is first shown with, see anim_style_changed()).
	void collect_matches(const Dom &p_dom, NodeId p_node, PseudoElement p_pseudo, const AncestorFilter *p_filter, CascadeResult &r_out, const ComputedStyle *p_parent = nullptr, bool p_starting = false);
	void consider(CascadeResult &r_out, const ExpandedDecl &p_decl, const DeclSet *p_set, uint32_t p_specificity, bool p_inline, uint32_t p_scope_distance = UINT32_MAX);
	uint64_t rank_of(const ExpandedDecl &p_decl, const DeclSet &p_set, uint32_t p_specificity, bool p_inline, uint32_t p_scope_distance) const;
	void compute_style(const Dom &p_dom, NodeId p_node, const ComputedStyle *p_parent, int p_parent_kw, PseudoElement p_pseudo, CascadeResult &p_cascade, ComputedStyle &r_style, int &r_kw);
	void apply_plain_declarations(const Vector<CssDeclaration> &p_decls, const String *p_base, ComputedStyle &r_style, const ComputedStyle *p_parent, const Dom *p_dom, NodeId p_node);
	StyleContext make_context(ComputedStyle &p_style, const ComputedStyle *p_parent, const Dom *p_dom, NodeId p_node) const;

	// ---- animation (style_animation.cpp) ----
	void anim_style_changed(Dom &p_dom, NodeId p_node, const ComputedStyle *p_parent, const ComputedStyle *p_old_displayed, ComputedStyle &r_new_base_and_displayed, bool p_had_old);
	// Whether a style change of an element that has no animation entry can start anything: a transition or a keyframe animation (or a
	// custom property one, which this answers yes to when it cannot tell). False means anim_style_changed() would leave no trace, so an
	// element that declares transitions and nothing runs costs a comparison, and can share its style with the others at rest.
	// p_old is the style the element showed before the change (null: none), p_new its style after.
	bool anim_change_may_start(const ComputedStyle *p_old, const ComputedStyle &p_new);
	// p_in_place: r_out already holds the displayed style with the animated longhands reset to the base's (anim_update_in_place()).
	void anim_apply_overlay(NodeId p_node, ElementAnim &r_anim, ComputedStyle &r_out, bool p_in_place = false);
	// The longhands the animations and transitions of p_anim write into a style, appended to r_props without repeats. False when one of
	// them cannot be written in place (a script animation, a custom property, a longhand that css_property_animates_in_place() refuses).
	bool anim_collect_props(const ElementAnim &p_anim, LocalVector<uint16_t> &r_props) const;
	// One tick of an element whose animations all animate in place: only the animated fields of its style are written and compared.
	// False, with nothing done, when the element has to take the whole-style path.
	bool anim_update_in_place(Dom &p_dom, StyleResult &r_result, NodeId p_node, ElementAnim &r_anim, int32_t p_slot);
	bool anim_custom_paint_only(Dom &p_dom, StyleResult &r_result, NodeId p_node, ElementAnim &r_anim, ComputedStyle &r_style);
	void anim_note_settled(ElementAnim &r_ea, bool p_running);
	void anim_build_keyframe(const Dom &p_dom, NodeId p_node, const ComputedStyle &p_base, const ComputedStyle *p_parent, const Vector<CssDeclaration> &p_decls, RunningAnimation &r_ra, KeyframeStyle &r_ks);
	// p_in_place: r_out is the displayed style of an element that animates in place, so what a script animation needs of the style under
	// it is the one longhand it is sampling, not a copy of the whole style.
	void anim_sample_keyframes(RunningAnimation &p_ra, ElementAnim &p_ea, ComputedStyle &r_out, double p_progress, bool p_script, int p_composite, bool p_in_place = false);
	// Script animations (style_script_animation.cpp).
	void script_apply(NodeId p_node, ElementAnim &r_anim, ComputedStyle &r_out, bool p_in_place = false);
	void script_update_finished(NodeId p_node, ElementAnim &r_anim);
	void script_rebuild_keyframes(const Dom &p_dom, NodeId p_node, const ComputedStyle &p_base, const ComputedStyle *p_parent, ElementAnim &r_anim);
	void script_tick(ElementAnim &r_anim); // gives the animations waiting for a start time one
	bool script_running(const ElementAnim &p_anim) const;
	void script_cleanup(NodeId p_node, ElementAnim &r_anim);
	uint32_t next_uid = 1;
	uint64_t next_script_order = 1;
	bool anim_interpolate_custom(const StringName &p_name, const CssTokenList *p_from, const CssTokenList *p_to, double p_t, const Color &p_current, CssTokenList &r_out, CustomLerpCache *p_cache = nullptr);
	void anim_custom_transitions(ElementAnim &r_anim, bool p_existed, const ComputedStyle &p_new_base, const ComputedStyle *p_old_displayed);
	// After anim_style_changed(): when the animated custom properties moved since the style was computed, computes it again with them.
	void anim_drop_transition(ElementAnim &r_ea, int p_index, NodeId p_node = INVALID_NODE);
	void cancel_css_animations(NodeId p_node, ElementAnim &r_ea, bool p_erase_if_empty, LocalVector<NodeId> *r_deferred_erase = nullptr);
	bool clear_pseudo_styles(StyleResult &r_result, NodeId p_node);
	void clear_hidden_subtree(Dom &p_dom, StyleResult &r_result, NodeId p_root, bool p_only_styled_or_dirty, LocalVector<NodeId> *r_deferred_anim_erase = nullptr);
	void anim_refresh_custom(Dom &p_dom, NodeId p_node, const ComputedStyle *p_parent, int p_parent_kw, CascadeResult &p_cascade, ComputedStyle &r_style, int &r_kw);
	bool anim_update_element(Dom &p_dom, StyleResult &r_result, NodeId p_node, ElementAnim &r_anim, LocalVector<NodeId> *r_deferred_anim_erase = nullptr);
	void anim_settle_moved(Dom &p_dom, NodeId p_node, ElementAnim &ea, bool p_running);
};

} // namespace HtmlUI
