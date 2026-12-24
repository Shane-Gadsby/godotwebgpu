/**************************************************************************/
/*  html_view_text_fx.cpp                                                 */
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

#include "html_view_text_fx.h"

#include "html_element.h"
#include "html_event.h"
#include "html_view.h"

#include "core/object/class_db.h"
#include "servers/text/text_server.h"

using namespace HtmlUI;

namespace {

const int MAX_GRAPHEMES = 20000; // a root with more text than this has no typewriter or effects: the cost has to stay bounded

bool is_space_char(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == 0xA0 || p_c == 0x3000 || p_c == 0x200B;
}

bool is_closing_char(char32_t p_c) {
	return p_c == ')' || p_c == ']' || p_c == '}' || p_c == '"' || p_c == '\'' || p_c == 0x2019 || p_c == 0x201D || p_c == 0xBB || p_c == 0x300D || p_c == 0xFF09;
}

// data-pause="400ms" | "0.4s" | "400" (milliseconds) | "input" (or "wait"): seconds, or -1 for a wait for input.
bool parse_pause(const String &p_text, float &r_seconds, bool &r_wait) {
	const String t = p_text.strip_edges().to_lower();
	r_wait = false;
	if (t == "input" || t == "wait") {
		r_wait = true;
		return true;
	}
	if (t.is_empty()) {
		return false;
	}
	if (t.ends_with("ms")) {
		r_seconds = t.substr(0, t.length() - 2).to_float() / 1000.0f;
	} else if (t.ends_with("s")) {
		r_seconds = t.substr(0, t.length() - 1).to_float();
	} else if (t.is_valid_float()) {
		r_seconds = t.to_float() / 1000.0f;
	} else {
		return false;
	}
	return r_seconds >= 0.0f;
}

// What one walk of a root's text collects.
struct Walk {
	HtmlView &view;
	const Dom &dom;
	const LayoutTree &tree;
	TextFxFrame &frame;
	int root_index;
	// Out.
	Vector<int> box_order; // BoxIds in reading order
	Vector<float> box_speed;
	Vector<int> box_chars;
	HashMap<int, float> pause_at; // grapheme index -> seconds before it
	Vector<int> waits;
	String text;
	Vector<int> grapheme_start;
	Vector<float> grapheme_speed;
	Vector<int> run_key; // what groups the graphemes into units for the word and line unit
	uint8_t unit = 0;
	int chars = 0;
	int words = 0;
	uint64_t hash = 14695981039346656037ULL;
	bool too_big = false;
	// The generated content of each element: the ::before and ::after boxes (the walk goes by the DOM, which has no node for them).
	const HashMap<NodeId, LocalVector<BoxId>> &before_boxes;
	const HashMap<NodeId, LocalVector<BoxId>> &after_boxes;
	// Nested typewriters: the runs of graphemes that belong to one, outermost only.
	struct Run {
		NodeId node = INVALID_NODE;
		int start;
		int end;
	};
	Vector<Run> runs;
	Vector<Run> effect_runs; // elements with an effect and no typewriter, in the text of a typewriter and not inside a nested one
	NodeId root_node = INVALID_NODE;
	int nested_depth = 0;

	Walk(HtmlView &p_view, const Dom &p_dom, const LayoutTree &p_tree, TextFxFrame &p_frame, int p_root_index, const HashMap<NodeId, LocalVector<BoxId>> &p_before, const HashMap<NodeId, LocalVector<BoxId>> &p_after) :
			view(p_view), dom(p_dom), tree(p_tree), frame(p_frame), root_index(p_root_index), before_boxes(p_before), after_boxes(p_after) {}

	// The text of a ::before or ::after box, in order.
	// A pseudo-element with a typewriter of its own is a root of its own (keyed by its element and p_flag), nested in this one when this
	// one has a typewriter; one with an effect only is an effect run.
	void add_generated(const HashMap<NodeId, LocalVector<BoxId>> &p_map, NodeId p_element, NodeId p_flag) {
		HashMap<NodeId, LocalVector<BoxId>>::ConstIterator it = p_map.find(p_element);
		if (!it) {
			return;
		}
		for (const BoxId top : it->value) {
			const ComputedStyle *cs = top < tree.boxes.size() ? tree.boxes[top].style : nullptr;
			const bool nested = cs && cs->game().typewriter_interval > 0.0f && root_node != INVALID_NODE;
			const bool effect = cs && cs->game().typewriter_interval <= 0.0f && cs->game().text_effect.is_valid() && root_node != INVALID_NODE && nested_depth == 0;
			const int start = chars;
			if (nested) {
				nested_depth++;
			}
			generated_text(top, 0);
			if (nested) {
				nested_depth--;
				if (nested_depth == 0 && chars > start) {
					runs.push_back({ p_element | p_flag, start, chars });
				}
			} else if (effect && chars > start) {
				effect_runs.push_back({ p_element | p_flag, start, chars });
			}
		}
	}

	void generated_text(BoxId p_box, int p_depth) {
		if (too_big || p_depth > 64) {
			return;
		}
		for (BoxId c = tree.boxes[p_box].first_child; c != INVALID_BOX && !too_big; c = tree.boxes[c].next_sibling) {
			const Box &cb = tree.boxes[c];
			if (cb.type == BOX_TEXT) {
				if (!cb.text.is_empty() && cb.text != String::chr(0x200B)) { // (the strut of a gradient is not text)
					add_box(INVALID_NODE, c);
				}
			} else {
				generated_text(c, p_depth + 1);
			}
		}
	}

	void add_pause(NodeId p_element) {
		static const StringName a_pause("data-pause"), a_time("time"), t_pause("godot-pause");
		const String *attr = dom.get_attribute(p_element, a_pause);
		if (!attr && dom.get(p_element).tag == t_pause) {
			attr = dom.get_attribute(p_element, a_time);
		}
		if (!attr) {
			return;
		}
		float seconds = 0.0f;
		bool wait = false;
		if (!parse_pause(*attr, seconds, wait)) {
			return;
		}
		if (wait) {
			if (nested_depth > 0) {
				return; // a wait inside the text of a nested typewriter is that one's
			}
			if (waits.is_empty() || waits[waits.size() - 1] != chars) {
				waits.push_back(chars);
			}
		} else {
			pause_at[chars] += seconds;
		}
	}

	void add_box(NodeId p_text_node, BoxId p_box) {
		const Box &b = tree.boxes[p_box];
		TextFxBox *info = frame.boxes.getptr(p_box);
		if (!info) {
			TextFxBox fresh;
			TextServer *ts = TS.ptr();
			const String lang = b.style ? String(b.style->lang) : String();
			const int len = b.text.length();
			fresh.grapheme_of_char.resize(len + 1);
			PackedInt32Array breaks = ts->string_get_character_breaks(b.text, lang);
			int start = 0;
			int g = 0;
			auto close = [&](int p_end) {
				fresh.grapheme_start.push_back(start);
				for (int i = start; i < p_end; i++) {
					fresh.grapheme_of_char.write[i] = g;
				}
				g++;
				start = p_end;
			};
			for (int i = 0; i < breaks.size(); i++) {
				const int e = CLAMP((int)breaks[i], start + 1, len);
				if (e > start) {
					close(e);
				}
			}
			if (start < len) {
				close(len);
			}
			fresh.grapheme_of_char.write[len] = MAX(g - 1, 0);
			// Words: a grapheme that starts one counts up; the spaces after a word are part of it.
			PackedInt32Array word_breaks = ts->string_get_word_breaks(b.text, lang);
			HashSet<int> word_starts;
			for (int i = 0; i + 1 < word_breaks.size(); i += 2) {
				word_starts.insert(word_breaks[i]);
			}
			int current = -1;
			fresh.word_of_grapheme.resize(g);
			for (int k = 0; k < g; k++) {
				if (word_starts.has(fresh.grapheme_start[k])) {
					current++;
				}
				fresh.word_of_grapheme.write[k] = MAX(current, 0);
			}
			frame.boxes[p_box] = fresh;
			info = frame.boxes.getptr(p_box);
		}
		const int g = info->grapheme_start.size();
		if (chars + g > MAX_GRAPHEMES) {
			too_big = true;
			return;
		}
		TextFxBoxLink link;
		link.root = root_index;
		link.base_char = chars;
		link.base_word = words;
		info->links.push_back(link);
		const float speed = b.style ? MAX(b.style->inherited_ui().typewriter_speed, 0.01f) : 1.0f;
		const int text_base = text.length();
		const int box_ordinal = box_order.size();
		for (int k = 0; k < g; k++) {
			grapheme_start.push_back(text_base + info->grapheme_start[k]);
			grapheme_speed.push_back(speed);
			int key = 0;
			if (unit == 1) {
				key = words + info->word_of_grapheme[k];
			} else if (unit == 2) {
				// The line the grapheme is on: the last fragment of the box that starts at or before its first code point (the space
				// at a break belongs to the line it ends).
				int frag = 0;
				const int ci = info->grapheme_start[k];
				for (int f = 0; f < b.text_fragments.size(); f++) {
					if (b.text_fragments[f].text_start <= ci) {
						frag = f;
					}
				}
				key = box_ordinal * 4096 + frag;
			}
			run_key.push_back(key);
		}
		box_order.push_back((int)p_box);
		box_chars.push_back(g);
		box_speed.push_back(speed);
		text += b.text;
		(void)p_text_node;
		chars += g;
		words += g > 0 ? info->word_of_grapheme[g - 1] + 1 : 0;
		hash = (hash ^ (uint64_t)b.text.hash64()) * 1099511628211ULL;
	}

	void walk(NodeId p_node, int p_depth) {
		if (p_depth > 256 || too_big) {
			return;
		}
		add_generated(before_boxes, p_node, ROOT_KEY_BEFORE);
		for (NodeId c = dom.get(p_node).first_child; c != INVALID_NODE && !too_big; c = dom.get(c).next_sibling) {
			const HtmlUI::Node &cn = dom.get(c);
			if (cn.internal) {
				continue;
			}
			if (cn.type == NODE_TEXT) {
				NodeBoxMap::ConstIterator it = tree.node_to_box.find(c);
				if (it && it->value < tree.boxes.size()) {
					const Box &b = tree.boxes[it->value];
					if (b.type == BOX_TEXT && b.node == c && b.pseudo == PSEUDO_ELEMENT_NONE && !b.text.is_empty()) {
						add_box(c, it->value);
					}
				}
			} else if (cn.type == NODE_ELEMENT) {
				// An element with a typewriter of its own is typed by it, when this one gets to it.
				NodeBoxMap::ConstIterator cb = tree.node_to_box.find(c);
				const ComputedStyle *cs = cb && cb->value < tree.boxes.size() ? tree.boxes[cb->value].style : nullptr;
				const bool nested = cs && cs->game().typewriter_interval > 0.0f && root_node != INVALID_NODE;
				const bool effect = cs && cs->game().typewriter_interval <= 0.0f && cs->game().text_effect.is_valid() && root_node != INVALID_NODE && nested_depth == 0;
				const int start = chars;
				if (nested) {
					nested_depth++;
				}
				walk(c, p_depth + 1);
				if (nested) {
					nested_depth--;
					if (nested_depth == 0 && chars > start) {
						runs.push_back({ c, start, chars });
					}
				} else if (effect && chars > start) {
					effect_runs.push_back({ c, start, chars });
				}
				add_pause(c);
			}
		}
		add_generated(after_boxes, p_node, ROOT_KEY_AFTER);
	}
};

} // namespace

// ---- Style and structure ----

const ComputedStyle *TextFx::_style_of_root(HtmlView &p_view, NodeId p_key) const {
	if (root_key_node(p_key) == p_key) {
		return p_view._style_of(p_key);
	}
	HashMap<NodeId, BoxId>::ConstIterator it = pseudo_box.find(p_key);
	return it && it->value < p_view.layout_tree.boxes.size() ? p_view.layout_tree.boxes[it->value].style : nullptr;
}

bool TextFx::_alive(const HtmlView &p_view, NodeId p_key, uint32_t p_generation) const {
	return p_view.dom.is_alive(root_key_node(p_key), p_generation);
}

void TextFx::_read_style(HtmlView &p_view, NodeId p_node, Root &r_root, bool &r_changed) {
	const ComputedStyle *st = _style_of_root(p_view, p_node);
	if (!st) {
		return;
	}
	const bool was_typewriter = r_root.typewriter;
	const String old_source = r_root.program.is_valid() ? r_root.program->source : String();
	const String new_source = st->game().text_effect.is_valid() ? st->game().text_effect->source : String();
	const bool changed = old_source != new_source || r_root.interval != st->game().typewriter_interval || r_root.unit != st->game().typewriter_unit || !(r_root.pauses == st->game().typewriter_pauses);
	r_root.program = st->game().text_effect;
	r_root.interval = st->game().typewriter_interval;
	r_root.unit = st->game().typewriter_unit;
	r_root.pauses = st->game().typewriter_pauses;
	r_root.typewriter = st->game().typewriter_interval > 0.0f;
	if (changed && r_root.program.is_valid()) {
		// A script effect nothing registered: the page and the line of the element that asks for it, and how to register it (task 646).
		for (const TextFxEffect &e : r_root.program->effects) {
			if (e.is_script() && !script_effects.has(e.script) && !warned_missing.has(e.script)) {
				warned_missing.insert(e.script);
				int line = 0, column = 0;
				p_view.source_place(p_node, StringName(), line, column);
				p_view.report_problem(HtmlConsole::LEVEL_WARNING, String(), line, column, p_node, vformat("text effect '%s'", String(e.script)), vformat("'%s' is not a text effect this view knows, so the text is drawn without it.", String(e.script)), vformat("Register it before the page loads with HtmlView.register_text_effect(\"%s\", effect), or check the spelling in the CSS.", String(e.script)));
			}
		}
	}
	if (changed) {
		r_changed = true;
		if (r_root.typewriter && !was_typewriter) {
			r_root.built = false; // it starts from the beginning
		}
		r_root.settled = false;
	}
}

void TextFx::_restart(HtmlView &p_view, Root &r_root) {
	r_root.elapsed = 0.0;
	r_root.typewriter_time = 0.0;
	r_root.revealed = r_root.typewriter ? 0 : r_root.char_count;
	r_root.released_waits = 0;
	r_root.waiting = false;
	r_root.started = false;
	r_root.finished = !r_root.typewriter;
	r_root.settled = false;
	r_root.revealed_at.clear();
	r_root.next_delegate = 0;
	if (r_root.typewriter) {
		r_root.revealed_at.resize_initialized(r_root.char_count); // a float is not zeroed by resize()
	}
	// The typewriters nested in it start again too, and wait for it to reach them.
	for (Delegate &d : r_root.delegates) {
		d.synced = 0;
		HashMap<NodeId, Root>::Iterator it = _alive(p_view, d.node, d.generation) ? roots.find(d.node) : roots.end();
		if (it && it->value.built && &it->value != &r_root) {
			_restart(p_view, it->value);
			it->value.held = true;
		}
	}
	// The effects in its text start again with it.
	for (const Delegate &d : r_root.effect_runs) {
		HashMap<NodeId, Root>::Iterator it = _alive(p_view, d.node, d.generation) ? roots.find(d.node) : roots.end();
		if (it && it->value.built && &it->value != &r_root) {
			it->value.elapsed = 0.0;
			it->value.settled = false;
		}
	}
}

void TextFx::_build_root(HtmlView &p_view, NodeId p_node, Root &r_root, int p_root_index) {
	Walk w(p_view, p_view.dom, p_view.layout_tree, frame, p_root_index, before_boxes, after_boxes);
	w.unit = r_root.unit;
	w.root_node = r_root.typewriter ? p_node : INVALID_NODE; // only a typewriter hands its text over to nested ones
	if (root_key_node(p_node) != p_node) {
		HashMap<NodeId, BoxId>::ConstIterator pb = pseudo_box.find(p_node);
		if (pb) {
			w.generated_text(pb->value, 0); // the text of a ::before or ::after
		}
	} else {
		w.walk(p_node, 0);
		w.add_pause(p_node); // a pause on the root itself comes after all of its text: nothing to do
	}
	const bool first = !r_root.built;
	const bool text_changed = !first && r_root.text_hash != w.hash;
	r_root.boxes.clear();
	int base = 0;
	for (int i = 0; i < w.box_order.size(); i++) {
		BoxRef ref;
		ref.box = (BoxId)w.box_order[i];
		ref.base_char = base;
		ref.chars = w.box_chars[i];
		base += ref.chars;
		r_root.boxes.push_back(ref);
	}
	r_root.text = w.text;
	r_root.grapheme_start = w.grapheme_start;
	r_root.char_count = w.chars;
	r_root.word_count = MAX(w.words, 1);
	r_root.text_hash = w.hash;
	r_root.waits.clear();
	for (int i = 0; i < w.waits.size(); i++) {
		// (A wait inside the text of a nested typewriter never gets here: the walk leaves it to that one. A wait at the very start is
		// the typewriter's own, held before its first grapheme.)
		if (w.waits[i] >= 0 && w.waits[i] < w.chars) {
			r_root.waits.push_back(w.waits[i]);
		}
	}
	// The typewriters nested in this one.
	Vector<Delegate> old_delegates = r_root.delegates;
	r_root.delegates.clear();
	for (const Walk::Run &run : w.runs) {
		Delegate d;
		d.node = run.node;
		d.generation = p_view.dom.get(root_key_node(run.node)).generation;
		d.start = run.start;
		d.end = run.end;
		for (const Delegate &o : old_delegates) {
			if (o.node == d.node && o.generation == d.generation && o.start == d.start && o.end == d.end) {
				d.synced = o.synced;
				d.activated_at = o.activated_at;
			}
		}
		r_root.delegates.push_back(d);
	}
	// The effects in its text: their clocks run from the reveal of their first glyph.
	r_root.effect_runs.clear();
	for (const Walk::Run &run : w.effect_runs) {
		Delegate d;
		d.node = run.node;
		d.generation = p_view.dom.get(root_key_node(run.node)).generation;
		d.start = run.start;
		d.end = run.end;
		r_root.effect_runs.push_back(d);
	}
	// The schedule: when each unit appears, from the style of its own text, the pauses of the root and of its elements. The text of a
	// nested typewriter takes no time here: it is typed by that one, and this one goes on when it is done.
	r_root.schedule.clear();
	if (r_root.typewriter) {
		const int n = w.chars;
		r_root.schedule.resize(n);
		auto pause_after = [&](int g) {
			// A pause after punctuation, when it ends a phrase: followed by a space or the end, or by a closing quote or bracket.
			const char32_t c = w.text[w.grapheme_start[g]];
			float after = 0.0f;
			for (const ComputedStyle::TypewriterPause &p : r_root.pauses) {
				if (p.chars.find_char(c) >= 0) {
					after = p.seconds;
					break;
				}
			}
			if (after <= 0.0f) {
				return 0.0f;
			}
			bool applies = g == n - 1;
			if (!applies) {
				const char32_t next = w.text[w.grapheme_start[g + 1]];
				bool next_pauses = false;
				for (const ComputedStyle::TypewriterPause &p : r_root.pauses) {
					next_pauses = next_pauses || p.chars.find_char(next) >= 0;
				}
				applies = !next_pauses && (is_space_char(next) || is_closing_char(next));
			}
			return applies ? after : 0.0f;
		};
		double t = 0.0;
		double run_time = 0.0;
		int run_index = 0;
		for (int g = 0; g < n; g++) {
			while (run_index < w.runs.size() && w.runs[run_index].end <= g) {
				run_index++;
			}
			const bool delegated = run_index < w.runs.size() && g >= w.runs[run_index].start;
			float before = 0.0f;
			if (const float *p = w.pause_at.getptr(g)) {
				before = *p;
			}
			if (delegated) {
				if (g == w.runs[run_index].start) {
					t += before;
					run_time = t;
				}
				r_root.schedule.write[g] = (float)run_time;
				if (g == w.runs[run_index].end - 1) {
					t += pause_after(g);
				}
				continue;
			}
			t += before;
			const bool first_of_run = g == 0 || r_root.unit == 0 || w.run_key[g] != w.run_key[g - 1];
			if (first_of_run) {
				run_time = t;
			}
			r_root.schedule.write[g] = (float)run_time;
			const bool last_of_run = g == n - 1 || r_root.unit == 0 || w.run_key[g + 1] != w.run_key[g];
			if (last_of_run) {
				t += (double)r_root.interval / (double)w.grapheme_speed[g];
				t += pause_after(g);
			}
		}
	}
	const double settle = r_root.program.is_valid() ? text_fx_settle_time(*r_root.program.ptr(), w.chars) : 0.0;
	r_root.settle_end = settle < 0.0 ? -1.0 : settle + (r_root.typewriter && !r_root.schedule.is_empty() ? (double)r_root.schedule[r_root.schedule.size() - 1] : 0.0);
	r_root.built = true;
	if (first || (text_changed && r_root.typewriter)) {
		_restart(p_view, r_root);
	} else {
		r_root.next_delegate = 0;
		while (r_root.next_delegate < r_root.delegates.size() && r_root.revealed >= r_root.delegates[r_root.next_delegate].end) {
			r_root.next_delegate++;
		}
		r_root.revealed = MIN(r_root.revealed, r_root.char_count);
		if (!r_root.typewriter) {
			r_root.revealed = r_root.char_count;
			r_root.finished = true;
		}
		if (r_root.typewriter) {
			r_root.revealed_at.resize_initialized(r_root.char_count);
		} else {
			r_root.revealed_at.clear(); // only a typewriter has a time a glyph appeared at; without one it is the time the text did
		}
		if (text_changed) {
			r_root.settled = false;
		}
	}
	TextFxRoot fr;
	fr.node = p_node;
	fr.program = r_root.program;
	fr.char_count = r_root.char_count;
	fr.word_count = r_root.word_count;
	fr.typewriter = r_root.typewriter;
	for (const Delegate &d : r_root.delegates) {
		fr.runs.push_back(Vector2i(d.start, d.end));
	}
	frame_of[p_node] = frame.roots.size();
	frame.roots.push_back(fr);
}

void TextFx::_build(HtmlView &p_view, const Vector<NodeId> &p_found) {
	frame.roots.clear();
	frame.boxes.clear();
	frame_of.clear();
	// The generated content of the elements, found once for all the roots.
	before_boxes.clear();
	after_boxes.clear();
	const LayoutTree &tree = p_view.layout_tree;
	for (uint32_t i = 0; i < tree.boxes.size(); i++) {
		const Box &b = tree.boxes[i];
		if (b.node == INVALID_NODE || b.type == BOX_TEXT || (b.pseudo != PSEUDO_ELEMENT_BEFORE && b.pseudo != PSEUDO_ELEMENT_AFTER)) {
			continue;
		}
		(b.pseudo == PSEUDO_ELEMENT_BEFORE ? before_boxes : after_boxes)[b.node].push_back((BoxId)i);
	}
	for (const NodeId node : p_found) {
		HashMap<NodeId, Root>::Iterator it = roots.find(node);
		if (it) {
			_build_root(p_view, node, it->value, frame.roots.size());
		}
	}
	_link_nested(p_view);
}

// Who is nested in whom: a typewriter inside the text of another one is held until the outer one gets to it.
void TextFx::_link_nested(HtmlView &p_view) {
	HashSet<NodeId> nested;
	for (KeyValue<NodeId, Root> &kv : roots) {
		for (const Delegate &d : kv.value.delegates) {
			HashMap<NodeId, Root>::Iterator it = roots.find(d.node);
			if (!it || !_alive(p_view, d.node, d.generation)) {
				continue;
			}
			nested.insert(d.node);
			if (it->value.parent != kv.key) {
				it->value.parent = kv.key;
				it->value.held = it->value.typewriter && !kv.value.finished && kv.value.revealed <= d.start;
			}
		}
	}
	// The effects in a typewriter's text take their clock from its reveal.
	HashSet<NodeId> clocked;
	for (KeyValue<NodeId, Root> &kv : roots) {
		for (const Delegate &d : kv.value.effect_runs) {
			HashMap<NodeId, Root>::Iterator it = roots.find(d.node);
			if (!it || it->value.typewriter || !_alive(p_view, d.node, d.generation) || &it->value == &kv.value) {
				continue;
			}
			clocked.insert(d.node);
			it->value.clock_parent = kv.key;
			it->value.clock_start = d.start;
		}
	}
	for (KeyValue<NodeId, Root> &kv : roots) {
		if (kv.value.clock_parent != INVALID_NODE && !clocked.has(kv.key)) {
			kv.value.clock_parent = INVALID_NODE;
		}
	}
	for (KeyValue<NodeId, Root> &kv : roots) {
		if (kv.value.parent != INVALID_NODE && !nested.has(kv.key)) {
			kv.value.parent = INVALID_NODE;
			kv.value.held = false;
		}
	}
}

void TextFx::_refresh_frame() {
	for (KeyValue<NodeId, Root> &kv : roots) {
		HashMap<NodeId, int>::ConstIterator fi = frame_of.find(kv.key);
		if (!fi || fi->value >= frame.roots.size()) {
			continue;
		}
		TextFxRoot &fr = frame.roots.write[fi->value];
		fr.revealed = kv.value.revealed;
		fr.elapsed = (float)kv.value.elapsed;
		fr.revealed_at = kv.value.revealed_at;
		fr.program = kv.value.program;
		fr.typewriter = kv.value.typewriter;
		fr.settled = kv.value.settled;
	}
}

const TextFxFrame *TextFx::sync(HtmlView &p_view, bool p_laid_out, bool p_changed) {
	const LayoutTree &t = p_view.layout_tree;
	const bool look = p_changed || p_laid_out || !found_valid || structure_dirty;
	Vector<NodeId> found;
	if (look) {
		pseudo_box.clear();
	}
	for (uint32_t i = 0; look && p_view.style_result.may_have_text_fx && i < t.boxes.size(); i++) { // (no style has an effect or a typewriter: no box to find)
		const Box &b = t.boxes[i];
		if (b.node == INVALID_NODE || b.type == BOX_TEXT || !b.style) {
			continue;
		}
		if (!b.style->game().text_effect.is_valid() && b.style->game().typewriter_interval <= 0.0f) {
			continue;
		}
		if (!p_view.dom.is_alive(b.node) || p_view.dom.get(b.node).type != NODE_ELEMENT) {
			continue;
		}
		if (b.pseudo == PSEUDO_ELEMENT_BEFORE || b.pseudo == PSEUDO_ELEMENT_AFTER) {
			// A ::before or ::after with a typewriter or effects of its own: a root, keyed by its element and which one it is.
			const NodeId key = b.node | (b.pseudo == PSEUDO_ELEMENT_BEFORE ? ROOT_KEY_BEFORE : ROOT_KEY_AFTER);
			if (!pseudo_box.has(key)) {
				pseudo_box[key] = (BoxId)i;
				found.push_back(key);
			}
			continue;
		}
		if (b.pseudo != PSEUDO_ELEMENT_NONE) {
			continue;
		}
		NodeBoxMap::ConstIterator it = t.node_to_box.find(b.node);
		if (!it || it->value != i) {
			continue;
		}
		found.push_back(b.node);
	}
	if (look) {
		found_roots = found;
		found_valid = true;
	} else {
		found = found_roots; // nothing but the clock moved: the same roots
	}
	if (found.is_empty()) {
		if (!roots.is_empty() || !frame.roots.is_empty()) {
			clear();
		}
		return nullptr;
	}
	bool set_changed = structure_dirty;
	Vector<NodeId> gone;
	for (const KeyValue<NodeId, Root> &kv : roots) {
		if (!found.has(kv.key)) {
			gone.push_back(kv.key);
		}
	}
	for (const NodeId n : gone) {
		roots.erase(n);
		set_changed = true;
	}
	for (const NodeId node : found) {
		const uint32_t generation = p_view.dom.get(root_key_node(node)).generation;
		HashMap<NodeId, Root>::Iterator it = roots.find(node);
		if (!it || it->value.generation != generation) {
			Root fresh;
			fresh.generation = generation;
			roots[node] = fresh;
			it = roots.find(node);
			set_changed = true;
		}
		bool changed = false;
		_read_style(p_view, node, it->value, changed);
		set_changed = set_changed || changed || !it->value.built;
	}
	if (set_changed || p_laid_out) {
		_build(p_view, found);
		structure_dirty = false;
	}
	frame.reduced_motion = p_view.env_valid && p_view.last_env.prefers_reduced_motion;
	frame.host = this;
	if (frame.reduced_motion) {
		// No reveal under reduced motion: the first picture already has the whole text.
		for (KeyValue<NodeId, Root> &kv : roots) {
			if (kv.value.built && kv.value.typewriter && !kv.value.finished) {
				_finish(p_view, kv.key, kv.value, "reduced");
			}
		}
	}
	_refresh_frame();
	return frame.roots.is_empty() ? nullptr : &frame;
}

void TextFx::clear() {
	roots.clear();
	frame.roots.clear();
	frame.boxes.clear();
	frame_of.clear();
	pending.clear();
	structure_dirty = true;
	found_valid = false;
}

// ---- Time ----

void TextFx::_queue(const HtmlView &p_view, NodeId p_node, const String &p_type, const String &p_key, int p_index, float p_progress) {
	const NodeId element = root_key_node(p_node); // (a pseudo-element's events go to its element)
	if (!p_view.dom.is_alive(element)) {
		return;
	}
	PendingEvent e;
	e.node = element;
	e.generation = p_view.dom.get(element).generation;
	e.type = p_type;
	e.key = p_key;
	e.index = p_index;
	e.progress = p_progress;
	pending.push_back(e);
}

NodeId TextFx::_element_of_grapheme(const HtmlView &p_view, const Root &p_root, int p_grapheme) const {
	for (const BoxRef &ref : p_root.boxes) {
		if (p_grapheme >= ref.base_char && p_grapheme < ref.base_char + ref.chars && ref.box < p_view.layout_tree.boxes.size()) {
			const Box &box = p_view.layout_tree.boxes[ref.box];
			if (box.node == INVALID_NODE && box.parent != INVALID_BOX) {
				// generated content: the text box has no node, the ::before or ::after box around it has the element's
				const NodeId owner = p_view.layout_tree.boxes[box.parent].node;
				return owner != INVALID_NODE && p_view.dom.is_alive(owner) ? owner : INVALID_NODE;
			}
			if (box.node != INVALID_NODE && p_view.dom.is_alive(box.node)) {
				return p_view.dom.get(box.node).parent;
			}
		}
	}
	return INVALID_NODE;
}

void TextFx::_reveal_to(HtmlView &p_view, NodeId p_node, Root &r_root, int p_to, bool p_events) {
	p_to = MIN(p_to, r_root.char_count);
	if (r_root.revealed_at.size() < r_root.char_count) {
		r_root.revealed_at.resize_initialized(r_root.char_count);
	}
	for (int g = r_root.revealed; g < p_to; g++) {
		r_root.revealed_at.write[g] = p_events ? (float)r_root.elapsed : (float)r_root.elapsed - 1000.0f;
		if (p_events) {
			const int s = r_root.grapheme_start[g];
			const int e = g + 1 < r_root.grapheme_start.size() ? r_root.grapheme_start[g + 1] : r_root.text.length();
			_queue(p_view, p_node, "typewriterchar", r_root.text.substr(s, e - s), g, (float)(g + 1) / (float)MAX(r_root.char_count, 1));
		}
	}
	r_root.revealed = MAX(r_root.revealed, p_to);
}

void TextFx::_finish(HtmlView &p_view, NodeId p_node, Root &r_root, const String &p_how) {
	// The typewriters nested in the text are done with it.
	for (const Delegate &d : r_root.delegates) {
		HashMap<NodeId, Root>::Iterator it = _alive(p_view, d.node, d.generation) ? roots.find(d.node) : roots.end();
		if (it && it->value.built && it->value.typewriter && !it->value.finished && &it->value != &r_root) {
			if (!it->value.started) {
				it->value.started = true;
				_queue(p_view, d.node, "typewriterstart", String(), 0, 0.0f);
			}
			it->value.held = false;
			_finish(p_view, d.node, it->value, p_how);
		}
	}
	_reveal_to(p_view, p_node, r_root, r_root.char_count, false);
	r_root.revealed = r_root.char_count;
	r_root.next_delegate = r_root.delegates.size();
	r_root.finished = true;
	r_root.waiting = false;
	r_root.released_waits = r_root.waits.size();
	_queue(p_view, p_node, "typewriterend", p_how, r_root.char_count, 1.0f);
}

// True when the root has reached a nested typewriter that is still typing; r_index is its place in the root's delegates.
bool TextFx::_delegate_active(HtmlView &p_view, const Root &p_root, int &r_index) const {
	if (p_root.next_delegate >= p_root.delegates.size()) {
		return false;
	}
	const Delegate &d = p_root.delegates[p_root.next_delegate];
	if (p_root.revealed != d.start || !_alive(p_view, d.node, d.generation)) {
		return false;
	}
	HashMap<NodeId, Root>::ConstIterator it = roots.find(d.node);
	if (!it || !it->value.built || !it->value.typewriter || it->value.finished || it->value.held) {
		return false;
	}
	r_index = p_root.next_delegate;
	return true;
}

bool TextFx::_in_run(const Root &p_root, int p_grapheme) {
	for (const Delegate &d : p_root.delegates) {
		if (p_grapheme >= d.start && p_grapheme < d.end) {
			return true;
		}
	}
	return false;
}

void TextFx::_advance(HtmlView &p_view, NodeId p_node, Root &r_root, double p_delta) {
	if (r_root.waiting) {
		return;
	}
	if (!r_root.started) {
		r_root.started = true;
		_queue(p_view, p_node, "typewriterstart", String(), 0, 0.0f);
	}
	r_root.typewriter_time += p_delta;
	const int n = r_root.char_count;
	int to = r_root.revealed;
	bool on_child = false;
	while (to < n && (double)r_root.schedule[to] <= r_root.typewriter_time) {
		if (r_root.released_waits < r_root.waits.size() && r_root.waits[r_root.released_waits] == to) {
			r_root.waiting = true;
			r_root.typewriter_time = (double)r_root.schedule[to];
			break;
		}
		if (r_root.next_delegate < r_root.delegates.size() && r_root.delegates[r_root.next_delegate].start == to) {
			// A typewriter of its own types the next stretch: it begins now, and this one waits until it has typed it.
			if (to > r_root.revealed) {
				_reveal_to(p_view, p_node, r_root, to, true); // what comes before it
			}
			Delegate &d = r_root.delegates.write[r_root.next_delegate];
			HashMap<NodeId, Root>::Iterator it = _alive(p_view, d.node, d.generation) ? roots.find(d.node) : roots.end();
			Root *child = it && it->value.built && it->value.typewriter && &it->value != &r_root ? &it->value : nullptr;
			if (child && child->held) {
				child->held = false;
				d.activated_at = r_root.elapsed;
				d.synced = 0;
			}
			if (r_root.revealed_at.size() < r_root.char_count) {
				r_root.revealed_at.resize_initialized(r_root.char_count);
			}
			// The times its graphemes appeared at, in this root's clock, for the effects that read age().
			const int known = child ? MIN(child->revealed, d.end - d.start) : 0;
			for (int g = d.synced; g < known; g++) {
				const float own = g < child->revealed_at.size() ? child->revealed_at[g] : 0.0f;
				r_root.revealed_at.write[d.start + g] = (float)(r_root.elapsed - (child->elapsed - own));
			}
			d.synced = MAX(d.synced, known);
			if (child && !child->finished) {
				r_root.typewriter_time = (double)r_root.schedule[to];
				on_child = true;
				break;
			}
			for (int g = d.synced; g < d.end - d.start; g++) {
				r_root.revealed_at.write[d.start + g] = (float)r_root.elapsed - 1000.0f;
			}
			r_root.revealed = d.end;
			r_root.next_delegate++;
			to = d.end;
			continue;
		}
		to++;
	}
	if (to > r_root.revealed) {
		_reveal_to(p_view, p_node, r_root, to, true);
	}
	if (on_child) {
		return;
	}
	if (r_root.waiting) {
		_queue(p_view, p_node, "typewriterwait", String(), r_root.revealed, (float)r_root.revealed / (float)MAX(n, 1));
	} else if (r_root.revealed >= n) {
		_finish(p_view, p_node, r_root, "finished");
	}
}

void TextFx::tick(HtmlView &p_view, double p_delta) {
	if (roots.is_empty()) {
		return;
	}
	const bool reduced = p_view.env_valid && p_view.last_env.prefers_reduced_motion;
	bool paint = reduced != last_reduced;
	last_reduced = reduced;
	Vector<NodeId> blips;
	for (KeyValue<NodeId, Root> &kv : roots) {
		Root &r = kv.value;
		if (!r.built || !_alive(p_view, kv.key, r.generation)) {
			continue;
		}
		if (reduced) {
			// No movement and no reveal: the text is whole at once.
			if (r.typewriter && !r.finished) {
				_finish(p_view, kv.key, r, "reduced");
				paint = true;
			}
			continue;
		}
		if (r.held) {
			continue; // nested in a typewriter that has not got to it yet
		}
		if (r.clock_parent != INVALID_NODE) {
			continue; // an effect in a typewriter's text: its clock is set below, from when the typewriter revealed it
		}
		r.elapsed += p_delta;
		const int before = r.revealed;
		if (r.typewriter && !r.finished) {
			_advance(p_view, kv.key, r, p_delta);
			paint = paint || r.revealed != before;
			// One blip a tick, for the last character that is not a space.
			for (int g = r.revealed - 1; g >= before; g--) {
				if (!is_space_char(r.text[r.grapheme_start[g]]) && !_in_run(r, g)) { // (a nested typewriter blips for its own text)
					const NodeId element = _element_of_grapheme(p_view, r, g);
					if (element != INVALID_NODE) {
						blips.push_back(element);
					}
					break;
				}
			}
		}
		if (r.program.is_valid() && r.program->uses_elapsed && !r.settled) {
			paint = true;
			if (r.settle_end >= 0.0 && r.elapsed >= r.settle_end && (!r.typewriter || r.finished)) {
				r.settled = true; // this is the last frame it changes
			}
		}
	}
	// The effects in the text of a typewriter run from the moment it revealed their first glyph, not from when the page was built.
	for (KeyValue<NodeId, Root> &kv : roots) {
		const Root &t = kv.value;
		if (!t.built || reduced || !_alive(p_view, kv.key, t.generation)) {
			continue;
		}
		for (const Delegate &d : t.effect_runs) {
			HashMap<NodeId, Root>::Iterator it = _alive(p_view, d.node, d.generation) ? roots.find(d.node) : roots.end();
			if (!it || !it->value.built || it->value.clock_parent != kv.key) {
				continue;
			}
			Root &e = it->value;
			double want = 0.0;
			if (t.finished || t.revealed > d.start) {
				const float at = d.start < t.revealed_at.size() ? t.revealed_at[d.start] : 0.0f;
				want = MAX(0.0, t.elapsed - (double)at);
			}
			e.elapsed = want;
			if (e.program.is_valid() && e.program->uses_elapsed && !e.settled && want > 0.0) {
				paint = true;
				if (e.settle_end >= 0.0 && e.elapsed >= e.settle_end) {
					e.settled = true;
				}
			}
		}
	}
	for (const NodeId element : blips) {
		p_view._ui_sound(ComputedStyle::SOUND_TYPE, element, true);
	}
	if (paint) {
		p_view.paint_soft = true; // the display list names what changed itself (the signatures of the boxes the text effects are in)
		p_view.queue_update();
	}
}

void TextFx::flush_events(HtmlView &p_view) {
	if (pending.is_empty()) {
		return;
	}
	Vector<PendingEvent> events = pending;
	pending.clear();
	for (const PendingEvent &e : events) {
		if (!p_view.dom.is_alive(e.node, e.generation) || !p_view._event_wanted(StringName(e.type))) {
			continue; // gone, or nothing listens to this type (task 721)
		}
		Ref<HtmlEvent> ev = p_view._new_event(e.type, e.node, true, false);
		ev->key = e.key;
		ev->detail = e.index;
		ev->progress = e.progress;
		p_view.dispatch_event(ev, e.node);
	}
}

// ---- The API ----

TextFx::Root *TextFx::_root(const HtmlView &p_view, NodeId p_node) {
	if (p_node == INVALID_NODE || !p_view.dom.is_alive(root_key_node(p_node))) {
		return nullptr;
	}
	HashMap<NodeId, Root>::Iterator it = roots.find(p_node);
	if (!it || it->value.generation != p_view.dom.get(root_key_node(p_node)).generation || !it->value.built) {
		return nullptr;
	}
	return &it->value;
}

bool TextFx::is_typewriter(HtmlView &p_view, NodeId p_node) {
	p_view.update_now();
	Root *r = _root(p_view, p_node);
	return r && r->typewriter;
}

bool TextFx::restart(HtmlView &p_view, NodeId p_node) {
	p_view.update_now();
	Root *r = _root(p_view, p_node);
	if (!r) {
		return false;
	}
	_restart(p_view, *r);
	p_view.paint_soft = true;
	p_view.queue_update();
	return true;
}

bool TextFx::skip(HtmlView &p_view, NodeId p_node) {
	p_view.update_now();
	Root *r = _root(p_view, p_node);
	if (!r || !r->typewriter || r->finished) {
		return false;
	}
	if (!r->started) {
		r->started = true;
		_queue(p_view, p_node, "typewriterstart", String(), 0, 0.0f);
	}
	_finish(p_view, p_node, *r, "skipped");
	p_view.paint_soft = true;
	p_view.queue_update();
	return true;
}

bool TextFx::continue_reveal(HtmlView &p_view, NodeId p_node) {
	Root *r = _root(p_view, p_node);
	if (!r) {
		return false;
	}
	int nested = 0;
	if (_delegate_active(p_view, *r, nested)) {
		return continue_reveal(p_view, r->delegates[nested].node); // the one typing now is the one waiting
	}
	if (!r->waiting) {
		return false;
	}
	r->released_waits++;
	r->waiting = false;
	return true;
}

// The accept: the typewriter that is typing now takes it. A nested one is that one, when the outer has got to it: the outer goes on when
// it is done (a second press then shows the rest of the outer one's text).
bool TextFx::advance(HtmlView &p_view, NodeId p_node) {
	Root *r = _root(p_view, p_node);
	if (!r || !r->typewriter || r->finished) {
		return false;
	}
	int nested = 0;
	if (_delegate_active(p_view, *r, nested)) {
		return advance(p_view, r->delegates[nested].node);
	}
	if (r->waiting) {
		return continue_reveal(p_view, p_node);
	}
	return skip(p_view, p_node);
}

bool TextFx::advance_all(HtmlView &p_view) {
	Vector<NodeId> nodes;
	for (const KeyValue<NodeId, Root> &kv : roots) {
		if (kv.value.parent == INVALID_NODE) { // a nested one is answered through the one it is nested in
			nodes.push_back(kv.key);
		}
	}
	bool any = false;
	for (const NodeId n : nodes) {
		any = advance(p_view, n) || any;
	}
	return any;
}

bool TextFx::has_running() const {
	for (const KeyValue<NodeId, Root> &kv : roots) {
		if (kv.value.built && kv.value.typewriter && !kv.value.finished) {
			return true;
		}
	}
	return false;
}

bool TextFx::is_running(HtmlView &p_view, NodeId p_node) {
	const Root *r = _root(p_view, p_node);
	return r && r->typewriter && !r->finished;
}

bool TextFx::is_waiting(HtmlView &p_view, NodeId p_node) {
	const Root *r = _root(p_view, p_node);
	return r && r->waiting;
}

int TextFx::get_revealed(HtmlView &p_view, NodeId p_node) {
	const Root *r = _root(p_view, p_node);
	return r ? r->revealed : 0;
}

int TextFx::get_count(HtmlView &p_view, NodeId p_node) {
	const Root *r = _root(p_view, p_node);
	return r ? r->char_count : 0;
}

void TextFx::register_effect(const StringName &p_name, const Ref<HtmlTextEffect> &p_effect) {
	if (p_effect.is_null()) {
		script_effects.erase(p_name);
	} else {
		script_effects[p_name] = p_effect;
	}
	warned_missing.erase(p_name);
}

void TextFx::unregister_effect(const StringName &p_name) {
	script_effects.erase(p_name);
}

bool TextFx::apply_script_effect(const StringName &p_name, const Vector<double> &p_args, const TextFxEnv &p_env, bool p_reduced_motion, GlyphFx &r_fx) {
	HashMap<StringName, Ref<HtmlTextEffect>>::Iterator it = script_effects.find(p_name);
	if (!it || it->value.is_null()) {
		if (!warned_missing.has(p_name)) {
			warned_missing.insert(p_name); // _read_style() has told the author, with the page and the line; this is for an effect it did not see
			print_verbose(vformat("HtmlView: -godot-text-effect names '%s', which is not a text effect this view knows (HtmlView.register_text_effect()).", String(p_name)));
		}
		return false;
	}
	if (p_reduced_motion && it->value->is_motion()) {
		return false;
	}
	if (proxy.is_null()) {
		proxy.instantiate();
	}
	HtmlGlyphFx &fx = *proxy.ptr();
	fx.index = (int)p_env.char_index;
	fx.count = (int)p_env.char_count;
	fx.word_index = (int)p_env.word_index;
	fx.word_count = (int)p_env.word_count;
	fx.elapsed = p_env.elapsed;
	fx.age = p_env.age;
	fx.reduced_motion = p_reduced_motion;
	if (fx.args.size() != p_args.size()) {
		fx.args.clear();
		for (int i = 0; i < p_args.size(); i++) {
			fx.args.push_back(p_args[i]);
		}
	} else {
		for (int i = 0; i < p_args.size(); i++) {
			fx.args[i] = p_args[i];
		}
	}
	fx.offset = Vector2();
	fx.rotation = 0.0f;
	fx.scale = Vector2(1, 1);
	fx.color = Color(1, 1, 1, 1);
	fx.visible = true;
	fx.replace_color = false;
	if (!it->value->process_glyph(proxy)) {
		return false;
	}
	r_fx.dx += fx.offset.x;
	r_fx.dy += fx.offset.y;
	r_fx.rotation += fx.rotation;
	r_fx.sx *= fx.scale.x;
	r_fx.sy *= fx.scale.y;
	if (fx.replace_color) {
		r_fx.tint.r = fx.color.r;
		r_fx.tint.g = fx.color.g;
		r_fx.tint.b = fx.color.b;
		r_fx.tint.a *= fx.color.a;
		r_fx.replace_rgb = true;
	} else {
		r_fx.tint = r_fx.tint * fx.color;
	}
	r_fx.visible = r_fx.visible && fx.visible;
	return true;
}

// ---- Script API ----

void HtmlView::_bind_text_fx_methods() {
	ClassDB::bind_method(D_METHOD("register_text_effect", "name", "effect"), &HtmlView::register_text_effect);
	ClassDB::bind_method(D_METHOD("unregister_text_effect", "name"), &HtmlView::unregister_text_effect);
	ClassDB::bind_method(D_METHOD("advance_typewriters"), &HtmlView::advance_typewriters);
	ClassDB::bind_method(D_METHOD("set_typewriter_accept", "enabled"), &HtmlView::set_typewriter_accept);
	ClassDB::bind_method(D_METHOD("get_typewriter_accept"), &HtmlView::get_typewriter_accept);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "typewriter_accept"), "set_typewriter_accept", "get_typewriter_accept");
}

void HtmlElement::_bind_text_fx_methods() {
	ClassDB::bind_method(D_METHOD("typewriter_restart"), &HtmlElement::typewriter_restart);
	ClassDB::bind_method(D_METHOD("typewriter_skip"), &HtmlElement::typewriter_skip);
	ClassDB::bind_method(D_METHOD("typewriter_continue"), &HtmlElement::typewriter_continue);
	ClassDB::bind_method(D_METHOD("typewriter_advance"), &HtmlElement::typewriter_advance);
	ClassDB::bind_method(D_METHOD("is_typewriter_running"), &HtmlElement::is_typewriter_running);
	ClassDB::bind_method(D_METHOD("is_typewriter_waiting"), &HtmlElement::is_typewriter_waiting);
	ClassDB::bind_method(D_METHOD("get_typewriter_revealed"), &HtmlElement::get_typewriter_revealed);
	ClassDB::bind_method(D_METHOD("get_typewriter_count"), &HtmlElement::get_typewriter_count);
}

bool HtmlElement::typewriter_restart() {
	HtmlView *v = _view();
	if (!v) {
		return false;
	}
	v->update_now(); // makes the state when the page has a typewriter or an effect
	return v->rare.is_made() && v->rare->text_fx.restart(*v, node);
}

bool HtmlElement::typewriter_skip() {
	HtmlView *v = _view();
	if (!v) {
		return false;
	}
	v->update_now(); // makes the state when the page has a typewriter or an effect
	return v->rare.is_made() && v->rare->text_fx.skip(*v, node);
}

bool HtmlElement::typewriter_continue() {
	HtmlView *v = _view();
	if (!v) {
		return false;
	}
	v->update_now(); // makes the state when the page has a typewriter or an effect
	return v->rare.is_made() && v->rare->text_fx.continue_reveal(*v, node);
}

bool HtmlElement::typewriter_advance() {
	HtmlView *v = _view();
	if (!v) {
		return false;
	}
	v->update_now(); // makes the state when the page has a typewriter or an effect
	return v->rare.is_made() && v->rare->text_fx.advance(*v, node);
}

bool HtmlElement::is_typewriter_running() const {
	HtmlView *v = _view();
	return v && v->rare.is_made() && v->rare->text_fx.is_running(*v, node);
}

bool HtmlElement::is_typewriter_waiting() const {
	HtmlView *v = _view();
	return v && v->rare.is_made() && v->rare->text_fx.is_waiting(*v, node);
}

int HtmlElement::get_typewriter_revealed() const {
	HtmlView *v = _view();
	return v && v->rare.is_made() ? v->rare->text_fx.get_revealed(*v, node) : 0;
}

int HtmlElement::get_typewriter_count() const {
	HtmlView *v = _view();
	return v && v->rare.is_made() ? v->rare->text_fx.get_count(*v, node) : 0;
}
