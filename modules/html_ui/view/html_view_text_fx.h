/**************************************************************************/
/*  html_view_text_fx.h                                                   */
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
#include "../paint/text_fx_frame.h"
#include "html_text_effect.h"

#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

class HtmlView;

// The typewriter and the text effects of dialogue (task 292). `-godot-typewriter` on an element reveals its text a unit at a time
// (grapheme, word or line, in logical order, so right-to-left and mixed text reveal in the order it is read), `-godot-text-effect`
// gives every glyph of its text a movement, a colour or an opacity (style/text_effects.h). Nothing here touches layout: a glyph
// that is not revealed yet keeps its room and is only not drawn, a moving glyph is only drawn somewhere else. The display list
// builder turns the state kept here into a GlyphFx per glyph (paint/text_fx_paint.cpp).
//
// HtmlView owns one TextFx; it calls sync() before it builds the display list, tick() and flush_events() from _frame().
//
// Events, on the element that has the typewriter, bubbling: `typewriterstart`, `typewriterchar` (key: the grapheme, detail: its index,
// progress), `typewriterwait` (the reveal stopped at a data-pause="input"), `typewriterend` (key: "finished", "skipped" or "reduced").
// Sound: -godot-sound-type is played once per tick that revealed a visible character, through the UI sound system, so the pitch range
// of -godot-sound-pitch varies it.

namespace HtmlUI {

// What a typewriter or effect root is keyed by: the element's node, or for the ::before or ::after of an element (task 351) its node
// with a flag set (a pseudo-element has no node of its own). Events, sounds and liveness go to the element, key_node().
static constexpr NodeId ROOT_KEY_BEFORE = 1u << 30;
static constexpr NodeId ROOT_KEY_AFTER = 1u << 29;
static inline NodeId root_key_node(NodeId p_key) {
	return p_key == INVALID_NODE ? p_key : (p_key & ~(ROOT_KEY_BEFORE | ROOT_KEY_AFTER));
}

class TextFx : public TextFxScriptHost {
	friend class ::HtmlView;

	struct BoxRef {
		BoxId box = INVALID_BOX;
		int base_char = 0;
		int chars = 0;
	};
	// A run of graphemes [start, end) of a root that is the text of a nested typewriter: the outer one stops at `start` until the nested
	// one has typed it, then goes on at `end`.
	struct Delegate {
		NodeId node = INVALID_NODE;
		uint32_t generation = 0;
		int start = 0;
		int end = 0;
		int synced = 0; // graphemes of the run whose time of appearing the outer root has copied from the nested one
		double activated_at = 0.0; // the outer root's elapsed time when the nested one was let go
	};
	struct Root {
		uint32_t generation = 0;
		// What the style says.
		Ref<TextFxProgram> program;
		float interval = 0.0f;
		uint8_t unit = 0;
		Vector<ComputedStyle::TypewriterPause> pauses;
		bool typewriter = false;
		// What the text is.
		Vector<BoxRef> boxes;
		String text; // all the graphemes' characters in order
		Vector<int> grapheme_start; // per grapheme: its offset in `text`
		Vector<float> schedule; // per grapheme: when the typewriter reveals it, in typewriter time
		Vector<int> waits; // the graphemes the reveal stops before until it is told to go on
		int char_count = 0;
		int word_count = 0;
		uint64_t text_hash = 0;
		double settle_end = -1.0; // elapsed time after which nothing the effects do changes any more; -1 never
		bool built = false;
		// Where it is.
		double elapsed = 0.0;
		double typewriter_time = 0.0;
		int revealed = 0;
		int released_waits = 0;
		bool waiting = false;
		bool started = false;
		bool finished = false;
		bool settled = false;
		Vector<float> revealed_at;
		// Nested typewriters.
		Vector<Delegate> delegates;
		int next_delegate = 0; // the first run the root has not been through
		NodeId parent = INVALID_NODE; // the typewriter this one is nested in
		bool held = false; // nested, and the outer typewriter has not reached it yet: it has not begun
		// Effects (no typewriter) in the text of a typewriter: their clock starts when the typewriter reveals their first glyph.
		Vector<Delegate> effect_runs;
		NodeId clock_parent = INVALID_NODE; // the typewriter whose reveal starts this effect's clock
		int clock_start = 0; // its grapheme the effect's text starts at
	};
	struct PendingEvent {
		NodeId node = INVALID_NODE;
		uint32_t generation = 0;
		String type;
		String key;
		int index = 0;
		float progress = 0.0f;
	};

	HashMap<NodeId, Root> roots;
	TextFxFrame frame;
	HashMap<StringName, Ref<HtmlTextEffect>> script_effects;
	HashSet<StringName> warned_missing;
	Vector<PendingEvent> pending;
	Ref<HtmlGlyphFx> proxy; // what script effects are handed, reused
	bool last_reduced = false;
	bool structure_dirty = true;
	// Script effect call context.
	Vector<int> frame_index; // root node -> index in frame.roots, rebuilt with the structure
	HashMap<NodeId, int> frame_of;
	HashMap<NodeId, LocalVector<BoxId>> before_boxes; // the ::before and ::after boxes of the elements, for the walk of a root's text
	HashMap<NodeId, LocalVector<BoxId>> after_boxes;
	HashMap<NodeId, BoxId> pseudo_box; // the box of each pseudo-element root (by its key), found by sync()
	Vector<NodeId> found_roots; // the roots sync() found on its last look through the boxes
	bool found_valid = false; // found_roots is what the boxes say

	const ComputedStyle *_style_of_root(HtmlView &p_view, NodeId p_key) const;
	bool _alive(const HtmlView &p_view, NodeId p_key, uint32_t p_generation) const;
	void _read_style(HtmlView &p_view, NodeId p_node, Root &r_root, bool &r_changed);
	void _build(HtmlView &p_view, const Vector<NodeId> &p_found);
	void _build_root(HtmlView &p_view, NodeId p_node, Root &r_root, int p_root_index);
	void _build_schedule(HtmlView &p_view, Root &r_root);
	void _refresh_frame();
	void _restart(HtmlView &p_view, Root &r_root);
	void _link_nested(HtmlView &p_view);
	bool _delegate_active(HtmlView &p_view, const Root &p_root, int &r_index) const;
	static bool _in_run(const Root &p_root, int p_grapheme);
	void _reveal_to(HtmlView &p_view, NodeId p_node, Root &r_root, int p_to, bool p_events);
	void _finish(HtmlView &p_view, NodeId p_node, Root &r_root, const String &p_how);
	void _advance(HtmlView &p_view, NodeId p_node, Root &r_root, double p_delta);
	void _queue(const HtmlView &p_view, NodeId p_node, const String &p_type, const String &p_key, int p_index, float p_progress);
	Root *_root(const HtmlView &p_view, NodeId p_node);
	NodeId _element_of_grapheme(const HtmlView &p_view, const Root &p_root, int p_grapheme) const;

public:
	// Before the display list is built: finds the elements that have a typewriter or effects, (re)builds what is known of their text
	// when layout ran or the set changed, and brings the state the builder reads up to date. Returns the frame, or null when no
	// element has either.
	// p_changed: the page changed since the last call (a layout, a dirty node, a forced paint); a tick of the clock alone is not one, and
	// the boxes are not looked through again for it (the set of roots cannot have changed).
	const TextFxFrame *sync(HtmlView &p_view, bool p_laid_out, bool p_changed = true);
	bool needs_tick() const { return !roots.is_empty() || !pending.is_empty(); }
	void tick(HtmlView &p_view, double p_delta);
	void flush_events(HtmlView &p_view);
	void clear();
	bool has_roots() const { return !roots.is_empty(); }
	// A typewriter that has not typed all of its text yet, whether it is typing or waiting for the reader.
	bool has_running() const;

	// The API (HtmlElement, HtmlView): p_node is the element that has the typewriter.
	bool is_typewriter(HtmlView &p_view, NodeId p_node);
	bool restart(HtmlView &p_view, NodeId p_node);
	bool skip(HtmlView &p_view, NodeId p_node);
	bool continue_reveal(HtmlView &p_view, NodeId p_node);
	bool advance(HtmlView &p_view, NodeId p_node);
	bool advance_all(HtmlView &p_view);
	bool is_running(HtmlView &p_view, NodeId p_node);
	bool is_waiting(HtmlView &p_view, NodeId p_node);
	int get_revealed(HtmlView &p_view, NodeId p_node);
	int get_count(HtmlView &p_view, NodeId p_node);
	void register_effect(const StringName &p_name, const Ref<HtmlTextEffect> &p_effect);
	void unregister_effect(const StringName &p_name);

	bool apply_script_effect(const StringName &p_name, const Vector<double> &p_args, const TextFxEnv &p_env, bool p_reduced_motion, GlyphFx &r_fx) override;
};

} // namespace HtmlUI
