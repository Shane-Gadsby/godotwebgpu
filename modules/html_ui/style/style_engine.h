/**************************************************************************/
/*  style_engine.h                                                        */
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

#include "computed_style.h"

#include "core/math/vector2.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/pair.h"

// Cascade, inheritance and computed values for one Dom. Owned by the style work package.
// Contract file: changing a public declaration here needs the lead's agreement (modules/html_ui/DESIGN.md).

namespace HtmlUI {

// What media and container queries are evaluated against.
struct MediaEnvironment {
	Vector2 viewport_size = Vector2(1280, 720); // CSS px
	float device_pixel_ratio = 1.0f;
	bool prefers_dark = false;
	bool prefers_reduced_motion = false;
	int prefers_contrast = 0; // (prefers-contrast): 0 no-preference, 1 more, 2 less, 3 custom (forced colours are on)
	bool forced_colors = false; // (forced-colors: active): author colours are replaced by the system palette (style/forced_colors.cpp)
	bool prefers_reduced_transparency = false;
	bool prefers_reduced_sound = false; // (-godot-prefers-reduced-sound: reduce): no CSS or browser has a sound preference, so this one is ours
	float text_scale = 1.0f; // Page-wide text size factor: every authored font size (not em or %) and the medium keyword are multiplied by it
	float min_font_size = 0.0f; // Computed font sizes under this (px) are raised to it; 0 is off
	bool input_gamepad = false; // (input: gamepad) extension, true once a joypad is connected
	bool hover = true; // (hover: hover)
	bool pointer_fine = true; // (pointer: fine)
	float root_font_size = 16.0f; // updated from the root element's computed font-size
	bool allow_hdr_colors = false; // color(srgb ...) keeps channels above 1 instead of clamping them (a Theme sheet's colours: Theme colours are floats)
	// What env() reads, as CSS text keyed by lower-case name (`safe-area-inset-top` -> `12px`). The view fills the standard
	// ones from the DisplayServer; a name that is not here makes env() use its fallback.
	HashMap<StringName, String> env_vars;
	uint64_t env_vars_serial = 0; // Not 0: the same number is the same env_vars (of one view), and they need no comparing.
	bool same_env_vars(const MediaEnvironment &p_other) const {
		if (env_vars_serial != 0 && env_vars_serial == p_other.env_vars_serial) {
			return true;
		}
		if (env_vars.size() != p_other.env_vars.size()) {
			return false;
		}
		for (const KeyValue<StringName, String> &kv : env_vars) {
			const String *o = p_other.env_vars.getptr(kv.key);
			if (!o || *o != kv.value) {
				return false;
			}
		}
		return true;
	}
};

struct StyleSheetEntry {
	const CssStyleSheetData *sheet = nullptr; // Not owned: `owner`, or the caller, keeps it for as long as this entry is.
	// What `sheet` lives in (CssStyleSheet::get_data_owner()). A view that drops a sheet reads its list again before the list is made
	// anew (HtmlView.get_theme_variants(), the engine's check for edited sheets), so the list holds the parse until then.
	Ref<RefCounted> owner;
	CascadeOrigin origin = ORIGIN_AUTHOR;
	int order = 0; // Document order among sheets of the same origin.
	// A sheet pulled in by `@import url(...) layer(name)`: all its rules sit in that layer (dotted name, "" with in_layer: an anonymous
	// layer of its own). The view resolves @import, so imported sheets come as entries of their own, before the importing sheet.
	bool in_layer = false;
	String layer;
	// Layers a sheet that imports others names with `@layer a, b;` before its first @import, as absolute dotted names: declared (so they
	// get their place in the order) before this entry's rules, which come before those of the importing sheet.
	Vector<String> declare_layers;
	// The @import rules this sheet was pulled in by, outermost first: `@import url(x.css) supports(display: grid) (min-width: 600px)` puts
	// the sheet's rules in only while both conditions hold, checked each time the index is built (the media one follows the view's size).
	Vector<const CssRule *> import_rules;
	// A confined mod's component sheet (task 829): its rules apply inside an element with this tag only, its layer names are its own,
	// it registers no page-wide property and it cannot move the component's element.
	StringName confine_tag;
	// A confined mod's sheet from HtmlMod::add_style_sheets() (task 937): confine_tag is then "#" and the mod's id, and the rules
	// apply inside an element with any of these tags.
	Vector<StringName> confine_tags;
	// The revision the sheet had when the engine took it (set_sheets()). A CssStyleSheet that is edited parses its text again in
	// place and frees the old rules, which the index points into: an entry whose revision moved is no longer used until the view hands
	// the sheets over again (a sheet with revision 0 is not tracked: nothing can edit it from outside).
	uint64_t revision = 0;
};

// Where a computed value came from: used by the editor's styles inspector.
struct MatchedDeclaration {
	const CssStyleSheetData *sheet = nullptr; // nullptr for the style attribute
	int rule_index = -1;
	int declaration_index = -1;
	uint32_t specificity = 0;
	CascadeOrigin origin = ORIGIN_AUTHOR;
	bool overridden = false;
};

// A style rule that matches an element, whatever it declares (the styles inspector's view: an emptied rule is still listed).
struct MatchedRule {
	const CssStyleSheetData *sheet = nullptr;
	int rule_index = -1;
	uint32_t specificity = 0; // Of the strongest selector of the rule that matches.
	CascadeOrigin origin = ORIGIN_AUTHOR;
	int declaration_count = 0; // Longhands it sets; 0 for a rule with no declaration at all.
};

// A transition or animation that finished (CSS Transitions / Animations: transitionend, animationend). Contract addition.
struct StyleEvent {
	NodeId node = INVALID_NODE;
	StringName type; // "transitionend" or "animationend"
	StringName name; // The property name (transitionend) or animation name (animationend).
	double elapsed_time = 0.0; // Seconds.
	// "finish", "cancel" and "remove" are events of an Animation object (Web Animations), not of the document: uid says which.
	uint32_t uid = 0;
};

// ---- Web Animations ----
// A keyframe as script gave it: CSS property names in kebab-case and their values as CSS text. Times are in milliseconds, as in
// the Web Animations API.
struct AnimationKeyframeSpec {
	double offset = -1.0; // < 0: none given (the engine spaces the keyframes out)
	double computed_offset = -1.0; // get_animation_keyframes(): where the keyframe really is
	String easing; // "" is linear
	String composite; // "", "auto", "replace", "add" or "accumulate"
	Vector<Pair<StringName, String>> properties;
};
struct AnimationTimingSpec {
	double delay = 0.0;
	double end_delay = 0.0;
	double iteration_start = 0.0;
	double iterations = 1.0; // INFINITY for infinite
	double duration = -1.0; // < 0: auto
	String direction = "normal";
	String fill = "auto";
	String easing = "linear";
	String composite = "replace";
};
struct AnimationHandle {
	enum Kind : uint8_t {
		SCRIPT,
		CSS_ANIMATION,
		CSS_TRANSITION
	};
	NodeId node = INVALID_NODE;
	uint32_t uid = 0;
	Kind kind = SCRIPT;
};
struct AnimationInfo {
	AnimationHandle::Kind kind = AnimationHandle::SCRIPT;
	String id;
	StringName name; // CSS_ANIMATION: animation-name; CSS_TRANSITION: the property
	String play_state; // idle, running, paused, finished
	bool pending = false;
	bool has_current_time = false;
	double current_time = 0.0; // ms
	bool has_start_time = false;
	double start_time = 0.0; // ms
	double playback_rate = 1.0;
	AnimationTimingSpec timing;
	double end_time = 0.0; // ms: computed timing
	double active_duration = 0.0;
	bool has_progress = false;
	double progress = 0.0;
	double current_iteration = 0.0;
	String replace_state = "active";
	bool in_effect = false;
};
enum AnimationCommand : uint8_t {
	ANIM_PLAY,
	ANIM_PAUSE,
	ANIM_REVERSE,
	ANIM_FINISH,
	ANIM_CANCEL,
	ANIM_SET_CURRENT_TIME, // the value is ms
	ANIM_CLEAR_CURRENT_TIME,
	ANIM_SET_START_TIME, // the value is ms
	ANIM_CLEAR_START_TIME,
	ANIM_SET_PLAYBACK_RATE,
	ANIM_PERSIST,
	ANIM_RETAIN, // a script object now refers to it
	ANIM_RELEASE,
};

// Scroll-driven animations: where the layout and the scroll positions put an animation on its timeline.
class TimelineProvider {
public:
	virtual ~TimelineProvider() {}
	// How far along its timeline's range the animation of p_subject is: 0 at the start of the range, 1 at its end, less than 0 before
	// it and more than 1 after it. False when the timeline is inactive: nothing to scroll, no such name, no layout yet.
	virtual bool timeline_progress(NodeId p_subject, const AnimationDef &p_def, double &r_progress) = 0;
};

// Tests only (tasks 685 and 686): on, the animation code does what it did before them (an entry and whole-style copies for every change of an
// element that declares a transition, keyframes and segments built again, settled entries ticked, script animations on the whole-style
// path, and the view's extra pass after a change), so one process shows the counts and the values before and after.
void html_ui_set_animation_legacy_for_test(bool p_legacy);
bool html_ui_animation_legacy_for_test();

class StyleEngine {
public:
	struct Impl;

private:
	Impl *impl = nullptr;

public:
	StyleEngine();
	~StyleEngine();

	// Elements that may run transitions or animations at once (0: no limit); one past it jumps to the end state.
	void set_max_animations(int32_t p_max);
	void set_user_agent_sheet_enabled(bool p_enabled); // Default on: the HTML UA stylesheet (style/ua_stylesheet.css)
	void set_quirks_mode(bool p_quirks); // The document is in quirks mode: the quirks UA rules apply (tables do not inherit the font, forms have a margin)
	void set_sheets(const Vector<StyleSheetEntry> &p_sheets); // Author sheets (<link>, <style>, HtmlView.stylesheets)
	// The same list with one sheet at its end that is new or written again, and that only matches elements which do not exist yet (the view
	// transition's rules for its own pseudo-elements): the rule index is made again, but no element is restyled for it (set_sheets() restyles
	// all of them).
	void set_sheets_adding_unmatched(const Vector<StyleSheetEntry> &p_sheets);
	// Returns whether the styles may be different now, so every element restyles; false when only the viewport's size changed and nothing
	// styled so far was computed from it (a view resized by the user restyles nothing then).
	bool set_environment(const MediaEnvironment &p_env);
	// (tests) false: a resize that something read the size of restyles every element and makes the index again, as it did before task 687.
	void set_resize_selective(bool p_enabled);
	// CSS.registerProperty(): registers a custom property as an @property rule would (typed, animatable, inherits as given), and wins
	// over an @property rule of the same name. Returns "" on success, else the error Chrome throws ("SyntaxError: Failed to execute ...").
	// p_has_initial is false when no initial value was given.
	String register_property(const String &p_name, const String &p_syntax, bool p_inherits, bool p_has_initial, const String &p_initial_value);
	const MediaEnvironment &get_environment() const;

	// Recomputes styles for nodes marked DIRTY_STYLE (and everything below them that inherits a changed value), or for
	// the whole tree when p_full. Clears DIRTY_STYLE/DIRTY_CHILD_STYLE and sets DIRTY_LAYOUT/DIRTY_PAINT where a value
	// that matters to layout/paint changed. Returns true if any computed value changed.
	bool update(Dom &p_dom, StyleResult &r_result, bool p_full = false);

	// A page that is used again from the start (HtmlView.from_pool(), task 625): every animation and transition is cancelled, and every
	// element that was or could be moving has its style forgotten, so that its next style is its first one (no transition from the
	// style it had, an animation starting at p_time, @starting-style applying again). The elements are only marked: the styles go
	// at the start of the next update(), where the engine drops them anyway. Returns how many elements it marked. Script animations
	// (Element.animate()) are not undone here: has_script_animations() says whether there are any.
	uint32_t reset_motion(Dom &p_dom, StyleResult &r_result, double p_time);
	bool has_script_animations() const;
	// Whether anything is running or waiting to be undone by reset_motion(): a running animation or transition, an event not yet delivered.
	bool has_motion() const;

	// Transitions and animations: advance to p_time (seconds since the view started). Marks the animated nodes dirty and
	// writes animated values into r_result. Returns true while anything is still running.
	bool animate(Dom &p_dom, StyleResult &r_result, double p_time);
	// What animate() has done since the last reset, for tests and tools: elements ticked in place (only their animated fields written and
	// compared) and on the whole-style path (the style copied, rebuilt and compared whole), and how many whole styles were built, copied and
	// compared on the way. Counts only.
	struct AnimationTickStats {
		uint64_t ticks_in_place = 0;
		uint64_t ticks_whole_style = 0;
		uint64_t style_constructions = 0; // A ComputedStyle default-constructed.
		uint64_t style_copies = 0; // A whole ComputedStyle assigned from another.
		uint64_t style_diffs = 0; // css_diff_styles() calls.
		uint64_t property_writes = 0; // Single longhands saved and reset in place.
		uint64_t property_diffs = 0; // Single longhands compared in place.
		// Tasks 685 and 686: what a style change of an element that declares a transition or an animation, and a tick, cost.
		uint64_t change_entries_made = 0; // ElementAnim entries anim_style_changed() made (and, when nothing started, took away again).
		uint64_t change_style_copies = 0; // Whole styles anim_style_changed() constructed or assigned.
		uint64_t change_longhand_compares = 0; // Longhand values it compared between the before-change and the after-change style.
		uint64_t change_text_compares = 0; // Of those, the ones done by serialising both to text.
		uint64_t keyframe_builds = 0; // Keyframe styles built (anim_build_keyframe()).
		uint64_t segment_builds = 0; // Per-property keyframe segment lists built.
		uint64_t entries_ticked = 0; // Entries of the animation map animate() took a tick of.
		// Task 686, the second round (VAL-4, VAL-9): the cost of an animated custom property.
		uint64_t custom_lerp_builds = 0; // Pairs of values of a custom property matched against their syntax (CssSyntaxLerp made).
		uint64_t custom_lerp_ticks = 0; // Values of a custom property mixed from a pair matched before.
		uint64_t custom_serialisations = 0; // Custom values written out as text to be compared.
		uint64_t custom_restyles = 0; // Ticks that sent an element to the style pass because a custom property moved.
		uint64_t custom_paint_only = 0; // Ticks that wrote the moved custom properties into the style and asked for a repaint, nothing more.
	};
	AnimationTickStats get_animation_tick_stats() const;
	void reset_animation_tick_stats();
	// Off, every element takes the whole-style path (the behaviour before animating in place existed); tests compare the two.
	void set_animate_in_place(bool p_enabled);
	// Whether any element has a transition or animation in progress. A restyle whose displayed values do not change yet (a transition that
	// has only just started) reports no change, so the view asks this to know it must keep ticking.
	bool has_active_animations() const;
	// Animations that follow a scroll or view timeline (animation-timeline) are applied again when the view says a scroll position
	// or the layout moved; they never keep animate() running by themselves.
	void set_timeline_provider(TimelineProvider *p_provider);
	bool has_timeline_animations() const;

	// Scrollbar parts (::-webkit-scrollbar and friends) are styled on demand, in the state the caller asks for (SB_STATE_*), not
	// by update(): a part has no element, and its states belong to the scrollbar. False when no rule matches. The serial changes
	// whenever an update changed a style, the sheets or the environment: what the caller cached is then stale.
	uint32_t get_style_serial() const;
	// Changes whenever a computed style may have changed, animations included (the style serial leaves those out): what a cache of
	// something read from the styles (a hit test's list of boxes with transforms) is keyed on.
	uint32_t get_computed_stamp() const;
	// What LayoutTree::hit_test() is keyed on: moves when an element gains or loses a transform, backface-visibility: hidden, or position: fixed or
	// sticky (also on a pseudo-element), and not with a style that only changed a value.
	uint32_t get_hit_stamp() const;
	bool has_pseudo_rules_for(PseudoElement p_pseudo);
	bool compute_part_style(Dom &p_dom, const StyleResult &p_result, NodeId p_node, PseudoElement p_pseudo, uint32_t p_state, ComputedStyle &r_style);

	// Whether this element has a keyframe animation that has not ended, or a transition in progress (a view transition is over when none
	// of its pseudo-elements does).
	bool node_has_running_animation(NodeId p_node) const;
	// `@view-transition { navigation: auto }` in the sheets that apply (inside @media and @supports too): the page opts in to the transition
	// a navigation to another page of the view gets (the other page has to as well).
	bool get_view_transition_navigation() const;
	// `@view-transition { types: a b }`: the types the transition of a navigation has, on the page that says so.
	const Vector<String> &get_view_transition_types() const;
	// The elements whose font-size a transition or a keyframe animation is changing right now (CSS Transitions / Animations
	// running on `font-size`). Their text is re-shaped at a new size every frame, which the painter draws from MSDF glyphs
	// when it can (paint/text_rendering.h). Empties r_nodes first.
	void get_font_size_animating(HashSet<NodeId> &r_nodes) const;

	// Web Animations (style/style_script_animation.cpp). The engine keeps every animation's state; HtmlAnimation objects are handles
	// (node, uid). An error is the text of the exception the browser would throw ("" when it worked).
	uint32_t create_script_animation(Dom &p_dom, NodeId p_node, const Vector<AnimationKeyframeSpec> &p_keyframes, const AnimationTimingSpec &p_timing, const String &p_id, String &r_error);
	bool get_animation_info(NodeId p_node, uint32_t p_uid, AnimationInfo &r_info) const;
	// getAnimations(): the relevant animations of p_node (and its subtree when p_subtree; INVALID_NODE is the whole document), in composite order.
	Vector<AnimationHandle> get_animations(const Dom &p_dom, NodeId p_node, bool p_subtree) const;
	String animation_command(Dom &p_dom, NodeId p_node, uint32_t p_uid, AnimationCommand p_command, double p_value = 0.0);
	String set_animation_timing(NodeId p_node, uint32_t p_uid, const AnimationTimingSpec &p_timing);
	String set_animation_id(NodeId p_node, uint32_t p_uid, const String &p_id);
	String set_animation_keyframes(Dom &p_dom, NodeId p_node, uint32_t p_uid, const Vector<AnimationKeyframeSpec> &p_keyframes);
	Vector<AnimationKeyframeSpec> get_animation_keyframes(NodeId p_node, uint32_t p_uid) const;
	// The longhands (and custom properties) the animation's effect changes.
	Vector<StringName> get_animation_properties(NodeId p_node, uint32_t p_uid) const;
	double get_timeline_time() const; // ms: document.timeline.currentTime
	uint32_t get_script_animation_count() const; // tests: the animations made from script the engine still keeps

	// Frees the user-agent sheets every engine shares (the module's teardown).
	static void release_shared_sheets();
	// Drops what is kept about a sheet's rules (see add_style_rule()): the sheet is going away.
	static void forget_sheet_expansions(const CssStyleSheetData *p_sheet);
	static uint64_t get_shared_expansion_hits_for_test(); // rules whose expansion a view took from another's (tests)
	uint32_t get_index_build_count_for_test() const; // how many times this engine built its rule index (tests)
	// The index of the style sheets a page links, which every view of the same sheets reads (Impl::SharedIndex; tests): how many views
	// took one another made, how many were made, this engine's (null: its own), and a switch that makes it register its sheets itself.
	static uint64_t get_shared_index_hits_for_test();
	static uint64_t get_shared_index_builds_for_test();
	uint32_t get_index_builds_for_test() const; // how many times this engine made its rule index (a sheet edit makes it again)
	static uint32_t get_shared_index_count_for_test(); // the indexes the cache holds
	const void *get_shared_index_for_test();
	void set_author_index_shared_for_test(bool p_shared);
	// The built-in sheet (or the quirks sheet) the engines share; tests read it.
	static const CssStyleSheetData *get_user_agent_sheet_for_test(bool p_quirks);
	// The user-agent snapshot (style/ua_snapshot.h; tests): whether the shared sheets and indexes came out of the embedded bytes,
	// those bytes (empty when the build left them out as stale), the stamp they must carry, the text of a sheet, a snapshot made from
	// a parse of the sheets now, and the shared index of a flag (a StyleEngine::Impl::UaIndex). A switch makes sheets made from here
	// on be parsed; release_shared_sheets() first.
	static bool user_agent_snapshot_loaded_for_test();
	static Vector<uint8_t> get_user_agent_snapshot_for_test();
	static Vector<uint8_t> get_user_agent_snapshot_stamp_for_test();
	static String get_user_agent_source_for_test(bool p_quirks);
	static Vector<uint8_t> build_user_agent_snapshot_for_test();
	static const void *get_shared_user_agent_index_for_test(bool p_quirks);
	// The user-agent sheet's typed values, which the first large page makes and the shared index keeps.
	static void prepare_shared_user_agent_values_for_test(bool p_quirks);
	// Frees this thread's scratch styles, which keep the last value written to each (a style record among them).
	static void release_thread_scratch_for_test();
	static void set_user_agent_snapshot_disabled_for_test(bool p_disabled);
	// The user-agent sheet is indexed once per process and flag (quirks or not) and every view reads that index beside its own, which
	// holds the author's rules only. Tests: the index this view reads (null when the user-agent sheet is off or not shared, and the
	// same pointer for every view that reads the same one), how many rules the view's own index holds, and a switch that makes this
	// view register the user-agent sheet into its own index instead, as every view did before the index was shared.
	const void *get_user_agent_index_for_test();
	uint32_t get_own_rule_count_for_test();
	void set_user_agent_index_shared_for_test(bool p_shared);

	// Script-set inline style (element.style.set_property). p_value "" removes it.
	// Returns false when nothing changed (the value is the one already written, a value that does not parse, or one taken back that was never set): nothing is marked.
	// r_invalid (task 650), when given, is set to true for the value that does not parse (or a property the engine does not have), and only then.
	bool set_inline_property(Dom &p_dom, NodeId p_node, const StringName &p_property, const String &p_value, bool *r_invalid = nullptr);
	// Whether any style of this engine read a font's own measures (an ex, ch, cap, ic or lh length): the view looks for those only then.
	bool has_font_metric_readers() const;
	// A face arrived or was registered: what the engine shares between elements (styles computed once for many) may hold lengths worked out
	// against the font that was there, so it is let go of. The view marks the elements that read those lengths (ComputedStyle::reads_font_metrics).
	void note_fonts_changed();
	// A script's number, length, angle, pair or colour written as the value it is (task 690): the number goes into the token of the
	// declaration the element already has, with no text made of it, no tokens made from that text and no attribute text made until the
	// attribute is read (Dom::materialize_style_text()). The answer is the one set_inline_property() gives for the same value as text.
	// r_handled false: the element's declaration is not in the shape that allows it (it has none, another unit, an !important, a
	// shorthand or another declaration that reaches the same property after it); nothing was touched and the caller writes the text.
	struct InlineTypedValue {
		enum Kind : uint8_t {
			NUMBER, // 0.5, one number
			LENGTH_PX, // 12px
			ANGLE_DEG, // 30deg
			PAIR_PX, // 4px 8px (translate)
			PAIR_NUMBER, // 2 3 (scale)
			COLOR, // rgba(r, g, b, a): v[0..2] the channels 0 to 255 rounded, v[3] the alpha
		};
		Kind kind = NUMBER;
		double v[4] = { 0.0, 0.0, 0.0, 0.0 };
	};
	bool set_inline_typed(Dom &p_dom, NodeId p_node, const StringName &p_property, const InlineTypedValue &p_value, bool &r_handled);
	// The style attribute of a control's part that is one number (`flex-grow:0.25`), as that number is written.
	void set_inline_number(Dom &p_dom, NodeId p_node, const StringName &p_property, const String &p_number);
	String get_inline_property(const Dom &p_dom, NodeId p_node, const StringName &p_property) const;

	// Computed value serialised as getComputedStyle() would (for the parity harness and the editor).
	String get_computed_value_text(const Dom &p_dom, const StyleResult &p_result, NodeId p_node, const StringName &p_property) const;
	// Serialises one property (longhand or custom property) from a computed style as getComputedStyle() would.
	static String get_property_value_text(const ComputedStyle &p_style, const StringName &p_property);
	// Computes the style of an element (or one of its pseudo-elements) without storing it in StyleResult: used when a reader
	// asks for a style inside a display: none subtree, which update() skips. Walks up to the nearest styled ancestor and
	// cascades down the unstyled chain, applying active script animations without mutating engine state. Returns false if the
	// node is dead or a requested pseudo-element is not generated.
	bool compute_on_demand(const Dom &p_dom, const StyleResult &p_result, NodeId p_node, ComputedStyle &r_style, PseudoElement p_pseudo = PSEUDO_ELEMENT_NONE, int *r_font_keyword = nullptr) const;
	// Tests: false makes update() style display: none subtrees in full, as before task 400, for equivalence comparison.
	void set_skip_hidden_subtrees_for_test(bool p_skip);
	bool is_skip_hidden_subtrees_enabled() const;
	// p_pseudo reads the rules of that pseudo-element of the element (::selection) instead of the element's own.
	Vector<MatchedDeclaration> get_matched_declarations(const Dom &p_dom, NodeId p_node, PseudoElement p_pseudo = PSEUDO_ELEMENT_NONE) const;
	// Every style rule that matches the element (an @media or @layer inside it counted as it is in force), with or without
	// declarations, one entry per rule: what get_matched_declarations() cannot say about a rule with none.
	Vector<MatchedRule> get_matched_rules(const Dom &p_dom, NodeId p_node) const;

	// Relative url() in inline style and <style> blocks resolve against this (the document's path). Contract addition.
	void set_document_base_path(const String &p_path);
	// transitionend/animationend events produced by update()/animate() since the last call, in order. Contract addition.
	bool has_pending_events() const;
	Vector<StyleEvent> take_events();
	// The finish, cancel and remove events of animations (StyleEvent::uid says which one), apart from the document's events above.
	Vector<StyleEvent> take_animation_events();

	// Style sharing (perf; never changes a result). Elements whose selector-visible features and ancestry are the same, and
	// whose parent style is the same, take the style of one that was already computed instead of running the cascade
	// (DESIGN.md "Style sharing"). The tests switch it off to compare. Stats count update() calls since the last reset:
	// elements that took a shared style without matching a selector, and elements that ran the cascade.
	struct SharingStats {
		uint32_t shared = 0;
		uint32_t cascaded = 0;
		uint32_t table_drops = 0; // sharing tables emptied whole because they were full (a cliff: every live entry went with the dead ones)
		uint32_t evicted = 0; // entries the tables let go of one by one, the oldest first
		uint32_t peak_styles = 0; // most styles alive at once (this pool and the one a full restyle compares with) at an element of a full restyle
	};
	// The fingerprint leaves the rule index holds (attribute selectors and tree-reading pseudo-classes) and whether element sharing is on.
	int32_t get_fingerprint_leaf_count() const;
	bool is_fingerprint_sharing_on() const;
	// The entries of the two sharing tables now.
	int32_t get_share_table_size() const;
	int32_t get_element_share_table_size() const;
	void set_style_sharing_enabled(bool p_enabled);
	bool is_style_sharing_enabled() const;
	// Pooled styles (DESIGN.md "Pooled styles"; never changes a result): elements the sharing above finds equal are on one slot of the
	// result's pool. Off, every element has a slot of its own and the sharing table keeps a copy per style, as before. The tests compare.
	void set_style_pooling_enabled(bool p_enabled);
	bool is_style_pooling_enabled() const;
	// Counting, not timing (task 400 part B): the ComputedStyle instances this engine and `p_result` hold now. `result_slots` are the
	// ones in the result's slot table, `table_copies` the copies the style sharing table keeps of a style to hand out, `animation_bases`
	// the copies an animated element keeps of its cascade result. Each is sizeof(ComputedStyle) bytes.
	struct StyleCounts {
		int64_t result_slots = 0;
		int64_t table_copies = 0;
		int64_t animation_bases = 0;
		int64_t styled_nodes = 0; // elements whose Node::style_index names a style
		int64_t unique_styles = 0; // distinct style instances elements point at
		int64_t total() const { return result_slots + table_copies + animation_bases; }
	};
	StyleCounts count_styles(const Dom &p_dom, const StyleResult &p_result) const;
	// Whether anything styled so far was computed from the viewport's height (a vh unit, a media query on the height); once true it stays true.
	bool is_viewport_height_dependent() const;
	SharingStats get_sharing_stats() const;
	void reset_sharing_stats();

	// Container queries (CSS Containment 3): style depends on layout. The engine evaluates @container rules and cq units
	// against the content box sizes the layout reported last (set_container_size()); until a container has one, nothing
	// inside it matches. After layout, the owner asks which elements are query containers, reports their content boxes, and
	// when set_container_size() returns true runs update() and layout again (the loop ends: a container's size does not
	// depend on what it contains on the axes that can be queried).
	bool has_container_queries() const; // An @container rule or a cq unit exists, so sizes matter.
	Vector<NodeId> get_query_containers() const; // Live elements whose container-type applies, in no particular order.
	// Reports one container's content box. Returns true when descendants were marked for restyle: only if the size changed
	// and some @container condition for this container changed its answer, or a cq unit is in use.
	bool set_container_size(Dom &p_dom, NodeId p_node, const Vector2 &p_content_size);
	// Anchored containers (container-type: anchored, CSS Anchor Positioning 2): `@container anchored(fallback: ...)` and the
	// engine's `anchored(-godot-side: ...)` ask where layout put the positioned box against its anchor. Same loop as the sizes:
	// report it after layout; true means descendants (and the container's pseudo-elements) were marked for restyle.
	// p_placed false: the box has no placement (not laid out, or not anchored), so no anchored() condition matches.
	struct AnchoredState {
		bool placed = false;
		bool fallback_used = false;
		PositionTryOption fallback;
		uint8_t side = 0; // AnchorSide
		uint8_t corner = 0; // AnchorCorner
		uint8_t writing = 0; // AnchorWriting bits
	};
	bool is_anchored_container(NodeId p_node) const;
	bool set_anchored_state(Dom &p_dom, NodeId p_node, const AnchoredState &p_state);
	// How many element styles update() computed (or took from the share cache) since the engine was made: for tests that
	// check an invalidation restyled only what it should.
	uint64_t get_restyled_element_count() const;
	uint32_t get_unkeyed_state_reads() const; // the state bits some selector reads on an element of any kind (a test hook: the rest are read on named ids, classes or tags only)
	uint64_t get_style_walk_children() const; // children the update's walk looked at since the engine was made (a work counter for the tests)
	uint32_t get_whole_style_updates_for_test() const; // updates that made a whole style (one that only patches inline values does not, task 815)
	// Custom properties without a private style copy for every descendant (task 684). `maps_built` is the number of custom property maps
	// made since the engine was made, `slot_copies` the style copies a changed inherited map made, `slot_moves` the elements that took
	// the copy another had made for the same old style and the same new map. `set_shared_custom_slots_for_test(false)` is the control:
	// every element a changed map reaches copies its style, and an element with nothing to add builds a map as it did.
	struct CustomCounts {
		uint64_t maps_built = 0;
		uint64_t maps_reused = 0;
		uint64_t slot_copies = 0;
		uint64_t slot_moves = 0;
	};
	CustomCounts get_custom_counts() const;
	void set_shared_custom_slots_for_test(bool p_on);
	// Task 771: the maps of custom properties the page's styles hold, as the memory they take: `maps` is every distinct map (a style's own
	// and the ones a chain reaches), `entries` what they hold between them (a chained map holds only what it adds over its parent's),
	// `resolved` what the maps of the styles say in all (the entries a flat copy for every style would hold), `longest_chain` the most
	// maps a lookup passes.
	struct CustomMapStats {
		uint64_t maps = 0;
		uint64_t entries = 0;
		uint64_t resolved = 0;
		int longest_chain = 0;
	};
	CustomMapStats get_custom_map_stats(const Dom &p_dom, const StyleResult &p_result) const;
	void set_chained_custom_maps_for_test(bool p_on); // false: every map is a flat copy of its parent's, as before task 771
	// Task 771: the elements below one a changed custom property reaches are not visited when none of them reads it (a bloom of what the
	// elements below each element read). `custom_subtrees_skipped` counts the subtrees left out of a walk, `custom_stale_fixed` the elements
	// below a skipped one that a later walk through them gave the map they should have had. `set_skip_custom_subtrees_for_test(false)` is the control.
	uint64_t get_custom_subtrees_skipped() const;
	uint64_t get_custom_stale_fixed() const;
	void set_skip_custom_subtrees_for_test(bool p_on);
	// Gives the elements an update left on an old map of custom properties (below a subtree it skipped) the one their parent has, so a comparison of
	// styles slot by slot sees what a full restyle gives. Nothing in the engine or the view needs it.
	void settle_custom_maps(Dom &p_dom, StyleResult &r_result);
	// What the rule matcher did since the engine was made (work counters for the tests, task 681): elements cascaded, selectors looked at
	// in the buckets and in the universal one, calls of the selector matcher, and the ones for a pseudo-element.
	struct MatchStats {
		uint64_t elements = 0; // cascades of an element's own style
		uint64_t candidates = 0; // selectors looked at, in every bucket
		uint64_t universal = 0; // of them, in the bucket every element looks at
		uint64_t tests = 0; // calls of the selector matcher
		uint64_t pseudo_candidates = 0; // selectors looked at for a pseudo-element
		uint64_t pseudo_tests = 0; // calls of the selector matcher for a pseudo-element
		uint64_t pseudo_cascades = 0; // cascades made for a pseudo-element
	};
	MatchStats get_match_stats() const;
	void set_brute_force_matching_for_test(bool p_on); // tests: every selector is tried against every element (the oracle for the buckets)
	// Task 678: the value of a declaration that means the same to every element is parsed once, when its rule is indexed, and copied into
	// the style of each element the rule reaches. False (tests): every declaration is parsed for every element, as before (the oracle).
	void set_prepared_values_for_test(bool p_on);
	// A page of fewer elements than this (256) does not type its own rules' values (the user-agent sheet's are always typed). Tests: 0 types them
	// on any page.
	void set_prepare_min_elements_for_test(uint32_t p_count);
	uint32_t get_prepared_bank_count_for_test() const; // styles that hold the typed values of this engine's own index
	static uint32_t get_ua_prepared_bank_count_for_test(bool p_quirks); // and of the shared user-agent index
	// Longhands compute_style() looked at since the engine was made (a work counter for the tests): the ones a rule declared and the few
	// that are always settled, not all of them.
	uint64_t get_compute_visits() const;
	void set_visit_every_longhand_for_test(bool p_on); // tests: look at every longhand for every element, as before (the control)
	uint32_t get_transition_style_copies() const; // ComputedStyle copies the running transitions hold between them (a count for the tests)
	uint64_t get_has_invalidation_steps() const; // anchors the :has() invalidation looked at since the process began (a work counter for the tests)
	uint64_t get_patched_element_count() const; // of them, the ones whose inline values were written into their style without a cascade
	bool get_container_size(NodeId p_node, Vector2 &r_size) const; // False: not a container, or no size reported yet.

	// Keyframes by name, for the animation code and the editor.
	const CssRule *find_keyframes(const StringName &p_name) const;
	// @font-face rules in effect, in order.
	Vector<const CssRule *> get_font_face_rules() const;
};

// The list of supported properties (generated from style/properties.json by style/css_properties_gen.py).
bool css_is_supported_property(const StringName &p_name);
// A property of Chrome (or a vendor prefix of it) that is a hint with nothing for this engine to change: `-webkit-font-smoothing`, `text-size-adjust`,
// `-webkit-tap-highlight-color`, `print-color-adjust` and the like. It is not supported (css_is_supported_property() is false and the declaration has no
// effect), but a style sheet that writes it, as every CSS reset and framework does, is not told it was ignored.
bool css_is_ignored_hint_property(const StringName &p_name);
Vector<StringName> css_get_supported_properties();
// The simple pseudo-classes the selector parser accepts (without the colon, in its table's order: `hover`, `-godot-gamepad`, ...), and
// the values :-godot-device() takes. Tools that list the dialect read these, so a new entry in the parser's table shows up there.
Vector<String> css_get_pseudo_class_names();
Vector<String> css_get_device_names();
// Every keyword in the engine's keyword tables (css_keyword_tables.h), once each: candidates an editor tries against a property.
Vector<String> css_get_keyword_vocabulary();
// The user agent style sheet's text, for tools that read the names it uses (::-godot-* pseudo-elements, godot-* elements).
String css_get_ua_stylesheet_text();

} // namespace HtmlUI
