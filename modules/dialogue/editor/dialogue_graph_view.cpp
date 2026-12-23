/**************************************************************************/
/*  dialogue_graph_view.cpp                                               */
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

#include "dialogue_graph_view.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/text_edit.h"
#include "scene/main/viewport.h"
#include "scene/scene_string_names.h"

using namespace DialogueTalk;

namespace {

const char *KINDS[] = { "line", "choice", "if", "set", "do", "cue", "jump", "call", "comment" };
const char *KIND_LABELS[] = { "Line", "Choice", "If", "Set", "Do", "Cue", "Jump", "Call", "Comment" };
const int KIND_COUNT = 9;

enum Where {
	W_ABOVE = 0,
	W_BELOW = 1,
	W_INSIDE = 2,
	W_ELSE = 3,
	W_END = 4,
};

enum MenuAction {
	M_UP = 1,
	M_DOWN,
	M_DELETE,
	M_EXTRACT,
	M_DETAILS,
	M_ADD_ELSE,
	M_REMOVE_ELSE,
	M_PLAY,
	M_RENAME,
	M_DELETE_NODE,
	M_DUPLICATE_NODE,
	M_NEW_NODE_HERE,
	M_ARRANGE,
	M_OPEN_TARGET,
	M_BASE_ABOVE = 100,
	M_BASE_BELOW = 200,
	M_BASE_INSIDE = 300,
	M_BASE_ELSE = 400,
	M_BASE_END = 500,
};

const Color PORT_IN(0.55, 0.78, 1.0);
const Color PORT_JUMP(1.0, 0.72, 0.3);
const Color PORT_CALL(0.55, 0.9, 0.6);
const Color TAG_COLOR(0.62, 0.68, 0.78);
const Color ERROR_TINT(1.0, 0.62, 0.62);
const Color WARNING_TINT(1.0, 0.9, 0.58);

struct RowSpec {
	const Stmt *s = nullptr;
	int depth = 0;
	bool is_else = false;
};

void flatten(const Stmt::Block &p_block, int p_depth, Vector<RowSpec> &r_out) {
	for (uint32_t i = 0; i < p_block.size(); i++) {
		const Stmt *s = p_block[i];
		if (s->type == ST_CHOICES) {
			if (!s->blocks.is_empty()) {
				flatten(s->blocks[0], p_depth, r_out);
			}
			continue;
		}
		RowSpec r;
		r.s = s;
		r.depth = p_depth;
		r_out.push_back(r);
		if (s->type == ST_CHOICE) {
			if (s->braced && !s->blocks.is_empty()) {
				flatten(s->blocks[0], p_depth + 1, r_out);
			}
		} else if (s->type == ST_IF) {
			if (!s->blocks.is_empty()) {
				flatten(s->blocks[0], p_depth + 1, r_out);
			}
			if (s->blocks.size() > 1) {
				RowSpec e;
				e.s = s;
				e.depth = p_depth;
				e.is_else = true;
				r_out.push_back(e);
				flatten(s->blocks[1], p_depth + 1, r_out);
			}
		}
	}
}

bool is_word_target(const String &p_target) {
	if (p_target.is_empty()) {
		return false;
	}
	for (int i = 0; i < p_target.length(); i++) {
		if (p_target[i] == ' ' || p_target[i] == '\t') {
			return false;
		}
	}
	return true;
}

bool is_dotted_name(const String &p_name) {
	if (p_name.is_empty()) {
		return false;
	}
	const Vector<String> parts = p_name.split(".", true);
	for (const String &p : parts) {
		if (!is_identifier(p)) {
			return false;
		}
	}
	return true;
}

Dictionary pairs_from_text(const String &p_text) {
	// `key:value other:"a value"` as a Dictionary, in the order written.
	Dictionary d;
	const Vector<String> words = split_words(p_text);
	for (const String &w : words) {
		const int c = w.find_char(':');
		if (c > 0) {
			d[w.substr(0, c)] = w.substr(c + 1);
		} else if (!w.is_empty()) {
			d[w] = "";
		}
	}
	return d;
}

Dictionary props_dict(const Stmt *p_s) {
	Dictionary d;
	for (int i = 0; i < p_s->props.size(); i++) {
		d[p_s->props[i].key] = p_s->props[i].value;
	}
	return d;
}

bool _same_ids(const Vector<int> &p_a, const Vector<int> &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (int i = 0; i < p_a.size(); i++) {
		if (p_a[i] != p_b[i]) {
			return false;
		}
	}
	return true;
}

String pairs_to_text(const Dictionary &p_pairs) {
	Vector<String> words;
	const Array keys = p_pairs.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String v = String(p_pairs[keys[i]]);
		words.push_back(String(keys[i]) + (v.is_empty() ? String() : ":" + v));
	}
	return join_words(words);
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------------
// The edit step every operation goes through

template <typename F>
bool DialogueGraphView::_edit(const String &p_label, F p_fn, EditKind p_kind) {
	ERR_FAIL_COND_V(res.is_null(), false);
	if (batch_depth > 0) {
		p_fn();
		return true;
	}
	emit_signal(SNAME("before_edit")); // the editor around this settles any typing first
	batch_depth++;
	const String before = res->get_source();
	p_fn();
	const String after = res->get_source(); // written from the tree, and every statement's line set
	batch_depth--;
	if (after == before) {
		keep_key = String();
		return false;
	}
	// What was written must read back as the tree it came from: if a writer and a reader ever disagree, the edit is undone and said.
	Tree again;
	Vector<Diagnostic> diagnostics;
	again.parse(after, diagnostics);
	if (!again.equals(res->get_tree())) {
		res->set_source(before);
		keep_key = String();
		refresh();
		_toast(TTR("That change could not be written as text and was undone."));
		return false;
	}
	if (p_kind != EDIT_LAYOUT) {
		refresh();
	}
	emit_signal(SNAME("edited"), p_label, before, after, (int)p_kind);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Looking things up

String DialogueGraphView::_key_of_node(const Node *p_node) const {
	if (p_node == cast_node && cast_node) {
		return "~cast";
	}
	return p_node && p_node->has_meta("key") ? String(p_node->get_meta("key")) : String();
}

Control *DialogueGraphView::_row_of(Control *p_inner) const {
	Control *c = p_inner;
	while (c && !Object::cast_to<GraphNode>(c->get_parent())) {
		c = Object::cast_to<Control>(c->get_parent());
	}
	return c;
}

int DialogueGraphView::_index_in_block(const Stmt *p_stmt) const {
	if (!p_stmt) {
		return -1;
	}
	const Stmt::Block *b = p_stmt->parent ? &p_stmt->parent->blocks[p_stmt->parent_block] : &res->get_tree().root;
	for (uint32_t i = 0; i < b->size(); i++) {
		if ((*b)[i] == p_stmt) {
			return i;
		}
	}
	return -1;
}

Vector<int> DialogueGraphView::_path_of(const Stmt *p_stmt) const {
	Vector<int> path;
	const Stmt *s = p_stmt;
	while (s) {
		path.insert(0, _index_in_block(s));
		if (s->parent) {
			path.insert(0, s->parent_block);
		}
		s = s->parent;
	}
	return path;
}

Stmt *DialogueGraphView::_stmt_at(const Vector<int> &p_path) const {
	if (res.is_null() || p_path.is_empty()) {
		return nullptr;
	}
	const Tree &tree = res->get_tree();
	if (p_path[0] < 0 || p_path[0] >= (int)tree.root.size()) {
		return nullptr;
	}
	Stmt *s = tree.root[p_path[0]];
	for (int i = 1; i + 1 < p_path.size(); i += 2) {
		const int block = p_path[i];
		const int idx = p_path[i + 1];
		if (block < 0 || block >= (int)s->blocks.size() || idx < 0 || idx >= (int)s->blocks[block].size()) {
			return nullptr;
		}
		s = s->blocks[block][idx];
	}
	return s;
}

int DialogueGraphView::_entry_id_of(const Stmt *p_stmt) const {
	const Stmt *s = p_stmt;
	while (s && s->parent) {
		s = s->parent;
	}
	return s ? s->id : 0;
}

String DialogueGraphView::_key_for_entry_id(int p_entry_id) const {
	Vector<String> keys;
	const Vector<Stmt *> entries = res->get_tree().get_entries_in_order(&keys);
	for (int i = 0; i < entries.size(); i++) {
		if (entries[i]->id == p_entry_id) {
			return keys[i];
		}
	}
	return String();
}

String DialogueGraphView::_unique_node_name(const String &p_base) const {
	HashSet<String> taken;
	for (uint32_t i = 0; i < res->get_tree().root.size(); i++) {
		taken.insert(res->get_tree().root[i]->name);
	}
	if (!taken.has(p_base)) {
		return p_base;
	}
	for (int n = 2;; n++) {
		const String candidate = p_base + "_" + itos(n);
		if (!taken.has(candidate)) {
			return candidate;
		}
	}
}

Vector<String> DialogueGraphView::get_entry_keys() const {
	Vector<String> keys;
	if (res.is_valid()) {
		res->get_tree().get_entries_in_order(&keys);
	}
	return keys;
}

GraphNode *DialogueGraphView::get_graph_node(const String &p_key) const {
	HashMap<String, EntryView>::ConstIterator it = views.find(p_key);
	return it ? it->value.node : nullptr;
}

static int _count_controls(const Node *p_node) {
	int n = 1;
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		n += _count_controls(p_node->get_child(i, false));
	}
	return n;
}

int DialogueGraphView::get_control_count() const {
	int n = 0;
	for (const KeyValue<String, EntryView> &kv : views) {
		n += _count_controls(kv.value.node);
	}
	if (cast_node) {
		n += _count_controls(cast_node);
	}
	return n;
}

int DialogueGraphView::get_connection_total() const {
	int n = 0;
	for (const KeyValue<String, EntryView> &kv : views) {
		for (int sid : kv.value.out_rows) {
			const Stmt *s = res->get_tree().get(sid);
			String file, node;
			if (s) {
				split_target(s->target, file, node);
				if (file.is_empty() && views.has(node)) {
					n++;
				}
			}
		}
	}
	return n;
}

String DialogueGraphView::entry_key_at_line(int p_line) const {
	if (res.is_null()) {
		return String();
	}
	Vector<String> keys;
	const Vector<Stmt *> entries = res->get_tree().get_entries_in_order(&keys);
	String found;
	for (int i = 0; i < entries.size(); i++) {
		if (entries[i]->line <= p_line) {
			found = keys[i];
		}
	}
	return found;
}

int DialogueGraphView::stmt_at_line(int p_line) const {
	if (res.is_null()) {
		return 0;
	}
	const Stmt *best = nullptr;
	int best_depth = -1;
	for (const KeyValue<int, Stmt *> &kv : res->get_tree().index) {
		const Stmt *s = kv.value;
		if (s->line != p_line || s->type == ST_CHOICES) {
			continue;
		}
		int depth = 0;
		for (const Stmt *p = s->parent; p; p = p->parent) {
			depth++;
		}
		if (depth > best_depth) {
			best = s;
			best_depth = depth;
		}
	}
	return best ? best->id : 0;
}

void DialogueGraphView::select_entry(const String &p_key, bool p_scroll) {
	GraphNode *gn = get_graph_node(p_key);
	if (!gn) {
		return;
	}
	pending_select_key = p_key;
	set_selected(gn);
	pending_select_key = String();
	if (p_scroll) {
		const Vector2 centre = gn->get_position_offset() + gn->get_size() / 2.0;
		set_scroll_offset(centre * get_zoom() - get_size() / 2.0);
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// Widgets

LineEdit *DialogueGraphView::_field(Control *p_into, const String &p_text, const String &p_placeholder, const String &p_field, int p_min_width, bool p_expand, const String &p_tooltip) {
	LineEdit *le = memnew(LineEdit);
	le->set_text(p_text);
	le->set_placeholder(p_placeholder);
	le->set_custom_minimum_size(Size2(p_min_width, 0));
	le->set_h_size_flags(p_expand ? Control::SIZE_EXPAND_FILL : Control::SIZE_FILL);
	le->set_select_all_on_focus(true);
	le->set_meta("orig", p_text);
	le->set_meta("field", p_field);
	if (!p_tooltip.is_empty()) {
		le->set_tooltip_text(p_tooltip);
	}
	p_into->add_child(le);
	le->connect(SceneStringName(text_submitted), callable_mp(this, &DialogueGraphView::_field_commit).bind((int64_t)le->get_instance_id(), p_field));
	le->connect(SceneStringName(focus_exited), callable_mp(this, &DialogueGraphView::_field_blur).bind((int64_t)le->get_instance_id(), p_field));
	return le;
}

Label *DialogueGraphView::_tag(Control *p_into, const String &p_text, const Color &p_color, const String &p_tooltip) {
	Label *l = memnew(Label);
	l->set_text(p_text);
	l->add_theme_color_override(SceneStringName(font_color), p_color);
	if (!p_tooltip.is_empty()) {
		l->set_tooltip_text(p_tooltip);
		l->set_mouse_filter(Control::MOUSE_FILTER_STOP);
	}
	p_into->add_child(l);
	return l;
}

// The line ID, small and grey at the end of a line or choice: translations and voice-over are found by it. The details (`[*]`) edit it.
void DialogueGraphView::_id_tag(Control *p_into, const Stmt *p_s) {
	const String id = p_s->get_tag("id");
	if (id.is_empty() && p_s->type == ST_CHOICE && p_s->text.is_empty()) {
		return; // a fallback with no text has nothing to translate
	}
	_tag(p_into, id.is_empty() ? TTR("no ID") : id, Color(0.62, 0.68, 0.76, id.is_empty() ? 0.55 : 0.85), id.is_empty() ? TTR("This one has no ID yet. Node > Add line IDs (or the Translate menu) gives every line one. Translations and voice-over are found by the ID.") : TTR("The line ID: translations and voice-over are found by it, and it stays the same when the text changes. Edit it in the details."));
}

Button *DialogueGraphView::_button(Control *p_into, const String &p_text, const String &p_tooltip, const Callable &p_pressed) {
	Button *b = memnew(Button);
	b->set_text(p_text);
	b->set_flat(true);
	b->set_tooltip_text(p_tooltip);
	b->set_focus_mode(Control::FOCUS_NONE);
	p_into->add_child(b);
	if (p_pressed.is_valid()) {
		b->connect(SceneStringName(pressed), p_pressed);
	}
	return b;
}

void DialogueGraphView::_toast(const String &p_message) {
	emit_signal(SNAME("toast"), p_message);
}

Control *DialogueGraphView::_make_row(const Stmt *p_s, int p_depth, bool p_else, bool &r_port, bool &r_call) {
	HBoxContainer *row = memnew(HBoxContainer);
	row->set_meta("sid", p_s->id);
	row->set_meta("else", p_else);
	r_port = false;
	r_call = false;
	if (p_depth > 0) {
		Control *indent = memnew(Control);
		indent->set_custom_minimum_size(Size2(p_depth * 18, 0));
		row->add_child(indent);
	}
	const int64_t row_id = (int64_t)row->get_instance_id();
	auto menu_button = [&]() {
		Button *b = _button(row, "...", TTR("Add below, move, delete and more"), Callable());
		b->connect(SceneStringName(pressed), callable_mp(this, &DialogueGraphView::_row_menu_pressed).bind(row_id, (int64_t)b->get_instance_id()));
	};
	if (p_else) {
		_tag(row, "else", TAG_COLOR);
		Control *fill = memnew(Control);
		fill->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		row->add_child(fill);
		menu_button();
		return row;
	}
	switch (p_s->type) {
		case ST_LINE: {
			OptionButton *who = memnew(OptionButton);
			who->set_fit_to_longest_item(false);
			who->set_custom_minimum_size(Size2(86, 0));
			who->set_tooltip_text(TTR("Who says it"));
			who->set_clip_text(true);
			int selected = -1;
			for (int i = 0; i < known_speakers.size(); i++) {
				who->add_item(known_speakers[i]);
				who->set_item_metadata(i, known_speakers[i]);
				if (known_speakers[i] == p_s->speaker) {
					selected = i;
				}
			}
			if (selected < 0) {
				who->add_item(p_s->speaker + " " + TTR("(not declared)"));
				selected = who->get_item_count() - 1;
				who->set_item_metadata(selected, p_s->speaker);
			}
			who->add_separator();
			who->add_item(TTR("New speaker..."));
			who->set_item_metadata(who->get_item_count() - 1, "\u0001new");
			who->select(selected);
			who->set_meta("prev", selected);
			row->add_child(who);
			who->connect(SceneStringName(item_selected), callable_mp(this, &DialogueGraphView::_speaker_selected).bind((int64_t)who->get_instance_id()));
			_field(row, p_s->mood, TTR("mood"), "mood", 52, false, TTR("How they say it: `marra (tired): ...`"));
			_field(row, p_s->text, TTR("What they say"), "text", 240, true);
			const bool bark_rules = p_s->actor_cooldown > 0.0 || p_s->has_priority || !Math::is_equal_approx(p_s->weight, 1.0) || p_s->interrupt || p_s->hold;
			Button *d = _button(row, p_s->once || !p_s->cond.is_empty() || p_s->cooldown > 0.0 || bark_rules ? "[*]" : "[ ]", TTR("Once, only if, bark rules (cooldown, priority, weight, interrupt), translator note, tags..."), Callable());
			d->connect(SceneStringName(pressed), callable_mp(this, &DialogueGraphView::_open_details).bind(p_s->id));
			_id_tag(row, p_s);
			menu_button();
		} break;
		case ST_CHOICE: {
			_tag(row, "-", TAG_COLOR);
			_field(row, p_s->text, TTR("What the player says (empty for a fallback)"), "text", 240, true);
			const bool mods = p_s->once || p_s->fallback || p_s->locked || !p_s->cond.is_empty() || p_s->cooldown > 0.0;
			Button *d = _button(row, mods ? "[*]" : "[ ]", TTR("Once, only if, locked, fallback, translator note, tags..."), Callable());
			d->connect(SceneStringName(pressed), callable_mp(this, &DialogueGraphView::_open_details).bind(p_s->id));
			_id_tag(row, p_s);
			menu_button();
		} break;
		case ST_IF: {
			_tag(row, p_s->elif ? "else if" : "if", TAG_COLOR);
			_field(row, p_s->expr, TTR("condition, such as Quest.met_keeper"), "expr", 240, true);
			menu_button();
		} break;
		case ST_SET: {
			_tag(row, "set", TAG_COLOR);
			_field(row, p_s->name, TTR("Quest.flag"), "name", 110, false);
			OptionButton *op = memnew(OptionButton);
			static const char *OPS[] = { "=", "+=", "-=", "*=", "/=" };
			int sel = 0;
			for (int i = 0; i < 5; i++) {
				op->add_item(OPS[i]);
				if (p_s->op == OPS[i] || (p_s->op.is_empty() && i == 0)) {
					sel = i;
				}
			}
			op->select(sel);
			row->add_child(op);
			op->connect(SceneStringName(item_selected), callable_mp(this, &DialogueGraphView::_op_selected).bind((int64_t)op->get_instance_id()));
			_field(row, p_s->expr, TTR("value"), "expr", 120, true);
			menu_button();
		} break;
		case ST_DO: {
			_tag(row, "do", TAG_COLOR);
			_field(row, p_s->expr, TTR("a call, such as Lighthouse.dim_lamp()"), "expr", 240, true);
			menu_button();
		} break;
		case ST_CUE: {
			_tag(row, "cue", TAG_COLOR);
			_field(row, p_s->name, TTR("name"), "name", 90, false, TTR("What the game listens for: `cue camera close_up marra`"));
			_field(row, join_words(p_s->args), TTR("arguments"), "args", 150, true);
			menu_button();
		} break;
		case ST_JUMP:
		case ST_CALL: {
			const bool call = p_s->type == ST_CALL;
			_tag(row, call ? "call" : "->", call ? PORT_CALL : PORT_JUMP, call ? TTR("Runs that node, then comes back here") : TTR("Goes to that node and does not come back"));
			_field(row, p_s->target, TTR("node, file:node or END"), "target", 200, true);
			menu_button();
			r_port = true;
			r_call = call;
		} break;
		case ST_COMMENT: {
			_tag(row, p_s->is_note ? "//:" : "//", TAG_COLOR);
			_field(row, p_s->text, TTR("a comment"), "text", 240, true);
			menu_button();
		} break;
		default: {
			_tag(row, stmt_type_name(p_s->type), TAG_COLOR);
			menu_button();
		} break;
	}
	return row;
}

void DialogueGraphView::_fill_entry(const String &p_key, Stmt *p_entry, EntryView &r_view) {
	GraphNode *gn = r_view.node;
	for (int i = gn->get_child_count(false) - 1; i >= 0; i--) {
		Node *c = gn->get_child(i, false);
		gn->remove_child(c);
		c->queue_free();
	}
	gn->clear_all_slots();
	r_view.rows.clear();
	r_view.out_rows.clear();
	gn->set_title((p_entry->type == ST_POOL ? String("pool ") : String()) + p_entry->name);

	HBoxContainer *head = memnew(HBoxContainer);
	gn->add_child(head);
	_field(head, p_entry->name, TTR("name"), "name", 110, false, TTR("The node's name: other nodes jump to it by this"));
	_tag(head, "when", TAG_COLOR, TTR("A guard: when several nodes share a name, the first whose `when` is true starts"));
	_field(head, p_entry->expr, TTR("always"), "when", 90, true);
	Button *nb = _button(head, "...", TTR("Node: play from here, rename, extract, delete"), Callable());
	nb->connect(SceneStringName(pressed), callable_mp(this, &DialogueGraphView::_entry_menu_pressed).bind(p_key, (int64_t)nb->get_instance_id()));
	gn->set_slot(0, true, 0, PORT_IN, false, 0, PORT_IN);

	Vector<RowSpec> specs;
	if (!p_entry->blocks.is_empty()) {
		flatten(p_entry->blocks[0], 0, specs);
	}
	for (int i = 0; i < specs.size(); i++) {
		bool port = false;
		bool call = false;
		Control *row = _make_row(specs[i].s, specs[i].depth, specs[i].is_else, port, call);
		gn->add_child(row);
		RowInfo info;
		info.row = row;
		info.stmt_id = specs[i].s->id;
		r_view.rows.push_back(info);
		const int slot = gn->get_child_count(false) - 1;
		if (port) {
			gn->set_slot(slot, false, 0, PORT_IN, true, 0, call ? PORT_CALL : PORT_JUMP);
			r_view.out_rows.push_back(specs[i].s->id);
		}
	}
	HBoxContainer *foot = memnew(HBoxContainer);
	gn->add_child(foot);
	Button *add_line = _button(foot, "+ " + TTR("Line"), TTR("Add a line at the end"), Callable());
	add_line->connect(SceneStringName(pressed), callable_mp(this, &DialogueGraphView::_add_pressed).bind(p_key, "line"));
	Button *add_choice = _button(foot, "+ " + TTR("Choice"), TTR("Add a choice at the end"), Callable());
	add_choice->connect(SceneStringName(pressed), callable_mp(this, &DialogueGraphView::_add_pressed).bind(p_key, "choice"));
	Button *add_more = _button(foot, "+ " + TTR("More..."), TTR("Add an if, set, do, cue, jump, call or comment at the end"), Callable());
	add_more->connect(SceneStringName(pressed), callable_mp(this, &DialogueGraphView::_add_pressed).bind(p_key, ""));
}

void DialogueGraphView::_renumber_rows(Stmt *p_entry, EntryView &r_view) {
	Vector<RowSpec> specs;
	if (!p_entry->blocks.is_empty()) {
		flatten(p_entry->blocks[0], 0, specs);
	}
	r_view.out_rows.clear();
	const int n = MIN(specs.size(), r_view.rows.size());
	for (int i = 0; i < n; i++) {
		r_view.rows.write[i].stmt_id = specs[i].s->id;
		r_view.rows[i].row->set_meta("sid", specs[i].s->id);
		if (!specs[i].is_else && (specs[i].s->type == ST_JUMP || specs[i].s->type == ST_CALL)) {
			r_view.out_rows.push_back(specs[i].s->id);
		}
	}
}

void DialogueGraphView::_build_entry(const String &p_key, Stmt *p_entry, EntryView &r_view) {
	GraphNode *gn = memnew(GraphNode);
	gn->set_name("n" + itos(++name_counter));
	gn->set_meta("key", p_key);
	gn->set_custom_minimum_size(Size2(380, 0));
	add_child(gn);
	r_view.node = gn;
	_fill_entry(p_key, p_entry, r_view);
}

void DialogueGraphView::_clear_all() {
	for (KeyValue<String, EntryView> &kv : views) {
		if (kv.value.node) {
			remove_child(kv.value.node);
			kv.value.node->queue_free();
		}
	}
	views.clear();
	if (cast_node) {
		remove_child(cast_node);
		cast_node->queue_free();
		cast_node = nullptr;
	}
	cast_signature = String();
	cast_ids.clear();
	speakers_signature = String();
	auto_positions.clear();
	clear_connections();
}

void DialogueGraphView::_prepare_speakers() {
	known_speakers.clear();
	speaker_names.clear();
	String sig;
	const Tree &tree = res->get_tree();
	for (const Stmt *sp : tree.find_all(ST_SPEAKER)) {
		if (!known_speakers.has(sp->name)) {
			known_speakers.push_back(sp->name);
			speaker_names[sp->name] = sp->display;
			sig += sp->name + "|";
		}
	}
	const Vector<String> casts = res->get_cast_paths();
	for (const String &c : casts) {
		const String path = DialogueResource::resolve_path(res->get_path(), c);
		if (path.is_empty()) {
			continue;
		}
		Ref<DialogueResource> cast = ResourceLoader::load(path, "DialogueResource");
		if (cast.is_null()) {
			continue;
		}
		const Dictionary speakers = cast->get_speakers();
		const Array keys = speakers.keys();
		for (int i = 0; i < keys.size(); i++) {
			const String id = keys[i];
			if (!known_speakers.has(id)) {
				known_speakers.push_back(id);
				speaker_names[id] = Dictionary(speakers[id]).get("name", "");
				sig += id + "|";
			}
		}
	}
	if (sig != speakers_signature) {
		// The speaker lists inside the lines' rows are out of date: every node is made again.
		const bool had = !speakers_signature.is_empty() || !views.is_empty();
		speakers_signature = sig;
		if (had) {
			for (KeyValue<String, EntryView> &kv : views) {
				kv.value.signature = String();
			}
		}
	}
}

void DialogueGraphView::_fill_cast() {
	GraphNode *gn = cast_node;
	for (int i = gn->get_child_count(false) - 1; i >= 0; i--) {
		Node *c = gn->get_child(i, false);
		gn->remove_child(c);
		c->queue_free();
	}
	gn->clear_all_slots();
	gn->set_title(TTR("Cast and speakers"));
	cast_ids.clear();
	const Tree &tree = res->get_tree();
	bool any = false;
	for (uint32_t i = 0; i < tree.root.size(); i++) {
		const Stmt *s = tree.root[i];
		if (s->type != ST_USE_CAST && s->type != ST_SPEAKER) {
			continue;
		}
		any = true;
		HBoxContainer *row = memnew(HBoxContainer);
		row->set_meta("sid", s->id);
		row->set_meta("else", false);
		gn->add_child(row);
		cast_ids.push_back(s->id);
		if (s->type == ST_USE_CAST) {
			_tag(row, "use cast", TAG_COLOR, TTR("Speakers from a .cast file, shared by several conversations"));
			_field(row, s->name, "res://dialogue/crew.cast", "name", 200, true);
		} else {
			_tag(row, "speaker", TAG_COLOR);
			_field(row, s->name, TTR("id"), "name", 70, false, TTR("What a line is written with: `marra: ...`"));
			_field(row, s->display, TTR("Name shown"), "display", 90, false);
			_field(row, pairs_to_text(props_dict(s)), TTR("portrait:res://a.png color:#e6b450"), "props", 150, true, TTR("Properties the dialogue box can use: portrait, color, voice..."));
		}
		Button *del = _button(row, "x", TTR("Remove"), Callable());
		del->connect(SceneStringName(pressed), callable_mp(this, &DialogueGraphView::_remove_top_pressed).bind(s->id));
	}
	if (!any) {
		_tag(gn, TTR("No speakers yet. Add one, or just add a line."), TAG_COLOR);
	}
	HBoxContainer *foot = memnew(HBoxContainer);
	gn->add_child(foot);
	Button *add_sp = _button(foot, "+ " + TTR("Speaker"), TTR("Declare someone who can speak"), Callable());
	add_sp->connect(SceneStringName(pressed), callable_mp(this, &DialogueGraphView::_ask_speaker).bind(0));
	Button *add_cast = _button(foot, "+ " + TTR("Cast file"), TTR("Use the speakers of a .cast file"), Callable());
	add_cast->connect(SceneStringName(pressed), callable_mp(this, &DialogueGraphView::_add_cast_pressed));
}

// ---------------------------------------------------------------------------------------------------------------------------
// Showing the tree

void DialogueGraphView::set_resource(const Ref<DialogueResource> &p_resource) {
	if (res == p_resource) {
		return;
	}
	_clear_all();
	res = p_resource;
	problems.clear();
	refresh();
}

void DialogueGraphView::set_text(const String &p_text) {
	ERR_FAIL_COND(res.is_null());
	res->set_source(p_text);
	refresh();
}

void DialogueGraphView::set_problems(const Array &p_problems) {
	problems = p_problems;
	_apply_problems();
}

void DialogueGraphView::refresh() {
	if (refreshing) {
		return;
	}
	refreshing = true;
	if (res.is_null()) {
		_clear_all();
		refreshing = false;
		return;
	}
	Tree &tree = res->get_tree_mutable();
	_prepare_speakers();
	Vector<String> keys;
	const Vector<Stmt *> entries = tree.get_entries_in_order(&keys);
	HashSet<String> live;
	Vector<String> fresh;
	for (int i = 0; i < entries.size(); i++) {
		const String &key = keys[i];
		live.insert(key);
		const String sig = tree.write_statement(entries[i]);
		HashMap<String, EntryView>::Iterator it = views.find(key);
		if (!it) {
			EntryView v;
			_build_entry(key, entries[i], v);
			v.signature = sig;
			views[key] = v;
			fresh.push_back(key);
		} else if (it->value.signature != sig && key != keep_key) {
			_fill_entry(key, entries[i], it->value);
			it->value.signature = sig;
		} else {
			it->value.signature = sig;
			_renumber_rows(entries[i], it->value);
		}
	}
	Vector<String> gone;
	for (const KeyValue<String, EntryView> &kv : views) {
		if (!live.has(kv.key)) {
			gone.push_back(kv.key);
		}
	}
	for (const String &k : gone) {
		GraphNode *gn = views[k].node;
		remove_child(gn);
		gn->queue_free();
		views.erase(k);
		auto_positions.erase(k);
	}
	_refresh_cast();
	// Where they are: the file's positions, else the ones put there when the node first showed.
	for (int i = 0; i < keys.size(); i++) {
		double x = 0.0, y = 0.0;
		bool found = false;
		tree.get_layout(keys[i], x, y, found);
		if (found) {
			views[keys[i]].node->set_position_offset(Vector2(x, y));
			auto_positions.erase(keys[i]);
		}
	}
	_place_nodes(fresh);
	_connect_wires();
	_apply_problems();
	keep_key = String();
	refreshing = false;
	if (!pending_focus_path.is_empty()) {
		callable_mp(this, &DialogueGraphView::_focus_pending).call_deferred();
	}
}

void DialogueGraphView::_refresh_cast() {
	const Tree &tree = res->get_tree();
	String sig;
	Vector<int> ids;
	for (uint32_t i = 0; i < tree.root.size(); i++) {
		const Stmt *s = tree.root[i];
		if (s->type == ST_USE_CAST || s->type == ST_SPEAKER) {
			sig += tree.write_statement(s);
			ids.push_back(s->id);
		}
	}
	bool created = false;
	if (!cast_node) {
		cast_node = memnew(GraphNode);
		cast_node->set_name("cast");
		cast_node->set_custom_minimum_size(Size2(420, 0));
		add_child(cast_node);
		created = true;
	}
	if (created || (sig != cast_signature && keep_key != "~cast") || !_same_ids(ids, cast_ids)) {
		_fill_cast();
	}
	cast_signature = sig;
	if (created) {
		double x = 0.0, y = 0.0;
		bool found = false;
		tree.get_layout("~cast", x, y, found);
		cast_node->set_position_offset(found ? Vector2(x, y) : Vector2(-520, 0));
	}
}

void DialogueGraphView::_place_nodes(const Vector<String> &p_fresh) {
	if (p_fresh.is_empty()) {
		return;
	}
	const Tree &tree = res->get_tree();
	HashMap<String, Vector2> sizes;
	for (const KeyValue<String, EntryView> &kv : views) {
		Vector2 size = kv.value.node->get_size();
		const Vector2 minimum = kv.value.node->get_combined_minimum_size();
		size = Vector2(MAX(size.x, minimum.x), MAX(size.y, minimum.y));
		const bool is_new = p_fresh.has(kv.key) || size.y < 40;
		if (is_new) {
			// Not laid out yet: a title, a row for each statement and the buttons.
			size = Vector2(380, 84 + kv.value.rows.size() * 34);
		}
		sizes[kv.key] = size;
	}
	const Vector<Tree::LayoutEntry> placed = tree.compute_layout(sizes, false, &auto_positions);
	for (int i = 0; i < placed.size(); i++) {
		HashMap<String, EntryView>::Iterator it = views.find(placed[i].name);
		if (it) {
			const Vector2 p(placed[i].x, placed[i].y);
			it->value.node->set_position_offset(p);
			auto_positions[placed[i].name] = p;
		}
	}
}

void DialogueGraphView::_connect_wires() {
	clear_connections();
	const Tree &tree = res->get_tree();
	for (const KeyValue<String, EntryView> &kv : views) {
		for (int port = 0; port < kv.value.out_rows.size(); port++) {
			const Stmt *s = tree.get(kv.value.out_rows[port]);
			if (!s) {
				continue;
			}
			String file, node;
			split_target(s->target, file, node);
			if (!file.is_empty()) {
				continue;
			}
			HashMap<String, EntryView>::ConstIterator to = views.find(node);
			if (to) {
				connect_node(kv.value.node->get_name(), port, to->value.node->get_name(), 0);
			}
		}
	}
}

void DialogueGraphView::_apply_problems() {
	if (res.is_null()) {
		return;
	}
	HashMap<int, int> worst; // line -> 0 none, 1 warning, 2 error
	HashMap<int, String> why;
	for (int i = 0; i < problems.size(); i++) {
		const Dictionary d = problems[i];
		const String sev = d.get("severity", "");
		if (sev == "info") {
			continue;
		}
		const int line = d.get("line", 0);
		const int rank = sev == "error" ? 2 : 1;
		if (rank > worst[line]) {
			worst[line] = rank;
			why[line] = String(d.get("message", ""));
		}
	}
	const Tree &tree = res->get_tree();
	Vector<String> keys;
	const Vector<Stmt *> entries = tree.get_entries_in_order(&keys);
	for (int i = 0; i < entries.size(); i++) {
		HashMap<String, EntryView>::Iterator it = views.find(keys[i]);
		if (!it) {
			continue;
		}
		int node_worst = worst.has(entries[i]->line) ? worst[entries[i]->line] : 0;
		for (const RowInfo &ri : it->value.rows) {
			const Stmt *s = tree.get(ri.stmt_id);
			int rank = 0;
			String message;
			if (s && worst.has(s->line) && !bool(ri.row->get_meta("else", false))) {
				rank = worst[s->line];
				message = why[s->line];
			}
			ri.row->set_modulate(rank == 2 ? ERROR_TINT : (rank == 1 ? WARNING_TINT : Color(1, 1, 1)));
			ri.row->set_tooltip_text(message);
			node_worst = MAX(node_worst, rank);
		}
		const String base = (entries[i]->type == ST_POOL ? String("pool ") : String()) + entries[i]->name;
		it->value.node->set_title(base + (node_worst == 2 ? "  [!]" : (node_worst == 1 ? "  [?]" : "")));
	}
	_apply_coverage();
}

void DialogueGraphView::set_coverage(const Dictionary &p_coverage) {
	coverage = p_coverage;
	_apply_problems();
}

void DialogueGraphView::_apply_coverage() {
	if (res.is_null() || coverage.is_empty()) {
		return;
	}
	const Dictionary lines = coverage.get("lines", Dictionary());
	const Dictionary choices = coverage.get("choices", Dictionary());
	const Dictionary conditions = coverage.get("conditions", Dictionary());
	const Color unreached(1.0, 0.55, 0.5);
	const Color partial(1.0, 0.86, 0.5);
	const Color covered(0.78, 1.0, 0.82);
	const Tree &tree = res->get_tree();
	Vector<String> keys;
	const Vector<Stmt *> entries = tree.get_entries_in_order(&keys);
	for (int i = 0; i < entries.size(); i++) {
		HashMap<String, EntryView>::Iterator it = views.find(keys[i]);
		if (!it) {
			continue;
		}
		int total = 0;
		int reached = 0;
		for (const RowInfo &ri : it->value.rows) {
			const Stmt *s = tree.get(ri.stmt_id);
			if (!s || bool(ri.row->get_meta("else", false))) {
				continue;
			}
			String note;
			Color tint(1, 1, 1);
			if (s->type == ST_LINE && lines.has(s->line)) {
				const int hits = lines[s->line];
				total++;
				if (hits > 0) {
					reached++;
					note = vformat(TTR("Said %d time(s) in the fuzzer's runs."), hits);
					tint = covered;
				} else {
					note = TTR("The fuzzer never reached this line.");
					tint = unreached;
				}
			} else if (s->type == ST_CHOICE && choices.has(s->line)) {
				const Dictionary c = choices[s->line];
				if (int(c.get("taken", 0)) > 0) {
					note = vformat(TTR("Taken %d time(s) in the fuzzer's runs."), int(c.get("taken", 0)));
					tint = covered;
				} else if (int(c.get("shown", 0)) == 0) {
					note = TTR("The fuzzer never showed this choice.");
					tint = unreached;
				} else if (int(c.get("enabled", 0)) == 0) {
					note = TTR("Shown, but always locked.");
					tint = unreached;
				} else {
					note = TTR("Shown, and never picked.");
					tint = partial;
				}
			} else if (s->type == ST_IF && conditions.has(s->line)) {
				const Dictionary c = conditions[s->line];
				const int yes = c.get("true", 0);
				const int no = c.get("false", 0);
				if (!bool(c.get("external", false)) && yes + no > 0 && (yes == 0 || no == 0)) {
					note = yes == 0 ? TTR("This condition was never true.") : TTR("This condition was never false.");
					tint = partial;
				}
			}
			if (note.is_empty()) {
				continue;
			}
			if (ri.row->get_modulate() == Color(1, 1, 1)) {
				ri.row->set_modulate(tint);
			}
			const String existing = ri.row->get_tooltip_text();
			ri.row->set_tooltip_text(existing.is_empty() ? note : existing + "\n" + note);
		}
		if (total > 0) {
			it->value.node->set_title(it->value.node->get_title() + vformat("  %d%%", int(Math::round(100.0 * reached / total))));
		}
	}
}

void DialogueGraphView::_focus_pending() {
	const Vector<int> path = pending_focus_path;
	pending_focus_path.clear();
	const Stmt *s = _stmt_at(path);
	if (!s) {
		return;
	}
	const String key = _key_for_entry_id(_entry_id_of(s));
	HashMap<String, EntryView>::Iterator it = views.find(key);
	if (!it) {
		return;
	}
	for (const RowInfo &ri : it->value.rows) {
		if (ri.stmt_id != s->id) {
			continue;
		}
		// The text field that matters is the last one that stretches.
		LineEdit *target = nullptr;
		for (int i = 0; i < ri.row->get_child_count(); i++) {
			LineEdit *le = Object::cast_to<LineEdit>(ri.row->get_child(i));
			if (le) {
				target = le;
			}
		}
		if (target) {
			target->grab_focus();
		}
		return;
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// Typing in a field

void DialogueGraphView::_field_commit(const String &p_text, int64_t p_edit, const String &p_field) {
	LineEdit *le = ObjectDB::get_instance<LineEdit>(ObjectID(p_edit));
	if (le) {
		_field_apply(le, p_text, p_field);
	}
}

void DialogueGraphView::_field_blur(int64_t p_edit, const String &p_field) {
	LineEdit *le = ObjectDB::get_instance<LineEdit>(ObjectID(p_edit));
	if (le) {
		_field_apply(le, le->get_text(), p_field);
	}
}

void DialogueGraphView::_field_apply(LineEdit *p_edit, const String &p_text, const String &p_field) {
	if (res.is_null() || refreshing || batch_depth > 0) {
		return;
	}
	const String orig = p_edit->get_meta("orig", "");
	if (p_text == orig) {
		return;
	}
	Control *row = _row_of(p_edit);
	GraphNode *gn = row ? Object::cast_to<GraphNode>(row->get_parent()) : nullptr;
	if (!gn) {
		return;
	}
	const String key = _key_of_node(gn);
	const bool is_head = row == gn->get_child(0, false) && gn != cast_node;
	const int sid = row->get_meta("sid", 0);
	const Tree &tree = res->get_tree();
	const Stmt *s = is_head ? nullptr : tree.get(sid);
	auto reject = [&](const String &p_why) {
		p_edit->set_text(orig);
		_toast(p_why);
	};
	keep_key = key;
	bool changed = false;
	if (is_head) {
		const Stmt *entry = _entry_for_key(key);
		if (p_field == "name") {
			if (!is_identifier(p_text)) {
				reject(TTR("A node's name is letters, digits and underscores, and does not start with a digit."));
				keep_key = String();
				return;
			}
			keep_key = String();
			changed = op_rename_node(key.get_slice("#", 0), p_text);
		} else if (entry) {
			Dictionary spec;
			spec["expr"] = p_text;
			changed = op_update(entry->id, spec, EDIT_FIELD);
		}
	} else if (s) {
		Dictionary spec;
		if (p_field == "mood") {
			if (p_text.contains("(") || p_text.contains(")") || p_text.contains(":")) {
				reject(TTR("A mood cannot have brackets or a colon in it."));
				keep_key = String();
				return;
			}
			spec["mood"] = p_text;
		} else if (p_field == "name") {
			if (s->type == ST_SET && !is_dotted_name(p_text)) {
				reject(TTR("`set` needs a name such as `Quest.flag` or `coins`."));
				keep_key = String();
				return;
			}
			if (s->type == ST_SPEAKER && !is_identifier(p_text)) {
				reject(TTR("A speaker's id is letters, digits and underscores."));
				keep_key = String();
				return;
			}
			if ((s->type == ST_CUE || s->type == ST_USE_CAST) && p_text.strip_edges().is_empty()) {
				reject(TTR("This needs a name."));
				keep_key = String();
				return;
			}
			if (s->type == ST_SPEAKER) {
				// Lines that used the old id follow it.
				const String old = s->name;
				Vector<int> lines;
				for (const Stmt *l : tree.find_all(ST_LINE)) {
					if (l->speaker == old) {
						lines.push_back(l->id);
					}
				}
				spec["name"] = p_text;
				keep_key = String();
				changed = _edit("Rename speaker", [&]() {
					res->update_statement(sid, spec);
					for (int lid : lines) {
						Dictionary d;
						d["speaker"] = p_text;
						res->update_statement(lid, d);
					}
				});
				if (changed) {
					p_edit->set_meta("orig", p_text);
				}
				return;
			}
			spec["name"] = p_text;
		} else if (p_field == "args") {
			Array a;
			const Vector<String> words = split_words(p_text);
			for (const String &w : words) {
				a.push_back(w);
			}
			spec["args"] = a;
		} else if (p_field == "props") {
			spec["props"] = pairs_from_text(p_text);
		} else if (p_field == "target") {
			if (!is_word_target(p_text.strip_edges())) {
				reject(TTR("A jump goes to `node`, `file:node` or `END`."));
				keep_key = String();
				return;
			}
			spec["target"] = p_text.strip_edges();
		} else if (p_field == "expr") {
			if ((s->type == ST_IF || s->type == ST_DO || s->type == ST_SET) && p_text.strip_edges().is_empty()) {
				reject(TTR("This needs an expression."));
				keep_key = String();
				return;
			}
			spec["expr"] = p_text;
		} else {
			spec[p_field] = p_text;
		}
		changed = op_update(sid, spec, EDIT_FIELD);
	}
	if (changed) {
		p_edit->set_meta("orig", p_text);
	}
	keep_key = String();
}

void DialogueGraphView::_speaker_selected(int p_index, int64_t p_option) {
	OptionButton *ob = ObjectDB::get_instance<OptionButton>(ObjectID(p_option));
	if (!ob) {
		return;
	}
	Control *row = _row_of(ob);
	if (!row) {
		return;
	}
	const int sid = row->get_meta("sid", 0);
	const String chosen = ob->get_item_metadata(p_index);
	if (chosen == "\u0001new") {
		ob->select((int)ob->get_meta("prev", 0));
		_ask_speaker(sid);
		return;
	}
	ob->set_meta("prev", p_index);
	Dictionary spec;
	spec["speaker"] = chosen;
	GraphNode *gn = Object::cast_to<GraphNode>(row->get_parent());
	keep_key = gn ? _key_of_node(gn) : String();
	op_update(sid, spec, EDIT_FIELD);
	keep_key = String();
}

void DialogueGraphView::_op_selected(int p_index, int64_t p_option) {
	OptionButton *ob = ObjectDB::get_instance<OptionButton>(ObjectID(p_option));
	Control *row = ob ? _row_of(ob) : nullptr;
	if (!row) {
		return;
	}
	Dictionary spec;
	spec["op"] = ob->get_item_text(p_index);
	GraphNode *gn = Object::cast_to<GraphNode>(row->get_parent());
	keep_key = gn ? _key_of_node(gn) : String();
	op_update(row->get_meta("sid", 0), spec, EDIT_FIELD);
	keep_key = String();
}

// ---------------------------------------------------------------------------------------------------------------------------
// Menus and dialogs

Stmt *DialogueGraphView::_entry_for_key(const String &p_key) const {
	Vector<String> keys;
	const Vector<Stmt *> entries = res->get_tree().get_entries_in_order(&keys);
	for (int i = 0; i < entries.size(); i++) {
		if (keys[i] == p_key) {
			return entries[i];
		}
	}
	return nullptr;
}

void DialogueGraphView::_ensure_dialogs() {
	if (menu) {
		return;
	}
	menu = memnew(PopupMenu);
	add_child(menu);
	menu->connect(SceneStringName(id_pressed), callable_mp(this, &DialogueGraphView::_menu_id_pressed));

	name_dialog = memnew(ConfirmationDialog);
	VBoxContainer *nv = memnew(VBoxContainer);
	name_hint = memnew(Label);
	nv->add_child(name_hint);
	name_edit = memnew(LineEdit);
	name_edit->set_custom_minimum_size(Size2(280, 0));
	nv->add_child(name_edit);
	name_dialog->add_child(nv);
	name_dialog->register_text_enter(name_edit);
	name_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DialogueGraphView::_rename_confirmed));
	add_child(name_dialog);

	details_dialog = memnew(AcceptDialog);
	details_dialog->set_title(TTR("Details"));
	details_dialog->set_ok_button_text(TTR("Apply"));
	details_dialog->add_cancel_button(TTR("Cancel"));
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	auto label = [&](const String &p_text) {
		Label *l = memnew(Label);
		l->set_text(p_text);
		grid->add_child(l);
	};
	label(TTR("Only if"));
	d_cond = memnew(LineEdit);
	d_cond->set_custom_minimum_size(Size2(320, 0));
	d_cond->set_placeholder(TTR("a condition: Player.coins >= 3"));
	d_cond->set_tooltip_text(TTR("Hidden when this is false (a choice can be shown greyed out instead: see Locked)"));
	grid->add_child(d_cond);
	label(TTR("Once"));
	d_once = memnew(CheckBox);
	d_once->set_text(TTR("Only the first time"));
	grid->add_child(d_once);
	label(TTR("Fallback"));
	d_fallback = memnew(CheckBox);
	d_fallback->set_text(TTR("Only when nothing else can be chosen"));
	grid->add_child(d_fallback);
	label(TTR("Locked"));
	d_locked = memnew(CheckBox);
	d_locked->set_text(TTR("Show it greyed out, with a reason, when its condition fails"));
	grid->add_child(d_locked);
	label(TTR("Reason"));
	d_reason = memnew(LineEdit);
	d_reason->set_placeholder(TTR("Costs 3 coins"));
	grid->add_child(d_reason);
	label(TTR("Cooldown (s)"));
	d_cooldown = memnew(SpinBox);
	d_cooldown->set_max(3600);
	d_cooldown->set_step(0.5);
	grid->add_child(d_cooldown);
	label(TTR("Actor cooldown (s)"));
	d_actor_cooldown = memnew(SpinBox);
	d_actor_cooldown->set_max(3600);
	d_actor_cooldown->set_step(0.5);
	d_actor_cooldown->set_tooltip_text(TTR("Bark rule: the same actor does not use this line (or pool) again for this long. The plain cooldown is for everyone."));
	grid->add_child(d_actor_cooldown);
	label(TTR("Priority"));
	HBoxContainer *prio = memnew(HBoxContainer);
	d_priority_on = memnew(CheckBox);
	d_priority_on->set_text(TTR("Set"));
	d_priority_on->set_tooltip_text(TTR("Bark rule: a higher priority is picked first and cuts off a lower bark that is showing. A line with none takes its pool's."));
	prio->add_child(d_priority_on);
	d_priority = memnew(SpinBox);
	d_priority->set_min(-100);
	d_priority->set_max(100);
	d_priority->set_step(1);
	prio->add_child(d_priority);
	grid->add_child(prio);
	label(TTR("Weight"));
	d_weight = memnew(SpinBox);
	d_weight->set_min(0.1);
	d_weight->set_max(100);
	d_weight->set_step(0.1);
	d_weight->set_tooltip_text(TTR("Bark rule: among lines that match equally well, how likely this one is to be picked."));
	grid->add_child(d_weight);
	label(TTR("Interrupt"));
	d_interrupt = memnew(CheckBox);
	d_interrupt->set_text(TTR("May cut off a bark of the same priority"));
	grid->add_child(d_interrupt);
	label(TTR("Hold"));
	d_hold = memnew(CheckBox);
	d_hold->set_text(TTR("Nothing cuts this bark off while it shows"));
	grid->add_child(d_hold);
	label(TTR("Translator note"));
	d_notes = memnew(TextEdit);
	d_notes->set_custom_minimum_size(Size2(320, 60));
	grid->add_child(d_notes);
	label(TTR("Tags"));
	d_tags = memnew(LineEdit);
	d_tags->set_placeholder(TTR("id:mar-0001 camera:wide"));
	d_tags->set_tooltip_text(TTR("`id` keys translations and voice-over: leave it be. Other tags are for your game."));
	grid->add_child(d_tags);
	details_dialog->add_child(grid);
	details_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DialogueGraphView::_details_confirmed));
	add_child(details_dialog);

	speaker_dialog = memnew(ConfirmationDialog);
	speaker_dialog->set_title(TTR("New speaker"));
	GridContainer *sg = memnew(GridContainer);
	sg->set_columns(2);
	Label *l1 = memnew(Label);
	l1->set_text(TTR("Id"));
	sg->add_child(l1);
	s_id = memnew(LineEdit);
	s_id->set_custom_minimum_size(Size2(220, 0));
	s_id->set_placeholder("marra");
	sg->add_child(s_id);
	Label *l2 = memnew(Label);
	l2->set_text(TTR("Name shown"));
	sg->add_child(l2);
	s_display = memnew(LineEdit);
	s_display->set_placeholder("Marra");
	sg->add_child(s_display);
	speaker_dialog->add_child(sg);
	speaker_dialog->register_text_enter(s_display);
	speaker_dialog->connect(SceneStringName(confirmed), callable_mp(this, &DialogueGraphView::_speaker_confirmed));
	add_child(speaker_dialog);
}

void DialogueGraphView::_ask_name(const String &p_mode, int p_sid, const String &p_title, const String &p_start, const String &p_hint) {
	_ensure_dialogs();
	name_mode = p_mode;
	name_sid = p_sid;
	name_dialog->set_title(p_title);
	name_hint->set_text(p_hint);
	name_edit->set_text(p_start);
	name_dialog->popup_centered();
	name_edit->grab_focus();
	name_edit->select_all();
}

void DialogueGraphView::_rename_confirmed() {
	const String name = name_edit->get_text().strip_edges();
	if (name_mode == "cast") {
		op_add_cast(name);
		return;
	}
	if (!is_identifier(name)) {
		_toast(TTR("A node's name is letters, digits and underscores, and does not start with a digit."));
		return;
	}
	if (name_mode == "node") {
		op_add_node(name, release_position);
	} else if (name_mode == "wire") {
		op_add_wired_node(name_sid, name, release_position);
	} else if (name_mode == "extract") {
		op_extract(name_sid, extract_count, name);
		extract_count = -1;
	} else if (name_mode == "rename") {
		const Stmt *s = res->get_tree().get(name_sid);
		if (s) {
			op_rename_node(s->name, name);
		}
	} else if (name_mode == "duplicate") {
		op_duplicate_node(name_sid);
	}
}

Control *DialogueGraphView::get_detail_field(const String &p_name) const {
	if (p_name == "cond") {
		return d_cond;
	} else if (p_name == "once") {
		return d_once;
	} else if (p_name == "cooldown") {
		return d_cooldown;
	} else if (p_name == "actor_cooldown") {
		return d_actor_cooldown;
	} else if (p_name == "priority_on") {
		return d_priority_on;
	} else if (p_name == "priority") {
		return d_priority;
	} else if (p_name == "weight") {
		return d_weight;
	} else if (p_name == "interrupt") {
		return d_interrupt;
	} else if (p_name == "hold") {
		return d_hold;
	}
	return nullptr;
}

void DialogueGraphView::_open_details(int p_sid) {
	_ensure_dialogs();
	const Dictionary d = res->get_statement(p_sid);
	if (d.is_empty()) {
		return;
	}
	details_sid = p_sid;
	const bool choice = String(d["type"]) == "choice";
	const bool pool = String(d["type"]) == "pool";
	details_dialog->set_title(choice ? TTR("Choice details") : (pool ? TTR("Pool details") : TTR("Line details")));
	d_cond->set_text(d["cond"]);
	d_cond->set_editable(!pool);
	d_once->set_pressed(d["once"]);
	d_once->set_disabled(pool);
	d_notes->set_editable(!pool);
	d_tags->set_editable(!pool);
	d_actor_cooldown->set_value(d["actor_cooldown"]);
	d_actor_cooldown->set_editable(!choice);
	d_priority_on->set_pressed(d["has_priority"]);
	d_priority_on->set_disabled(choice);
	d_priority->set_value(d["priority"]);
	d_priority->set_editable(!choice);
	d_weight->set_value(d["weight"]);
	d_weight->set_editable(!choice && !pool);
	d_interrupt->set_pressed(d["interrupt"]);
	d_interrupt->set_disabled(choice);
	d_hold->set_pressed(d["hold"]);
	d_hold->set_disabled(choice);
	d_fallback->set_pressed(d["fallback"]);
	d_fallback->set_disabled(!choice);
	d_fallback->set_tooltip_text(choice ? String() : TTR("Only a choice can be a fallback."));
	d_locked->set_pressed(d["locked"]);
	d_locked->set_disabled(!choice);
	d_locked->set_tooltip_text(choice ? String() : TTR("Only a choice can be locked."));
	d_reason->set_text(d["locked_reason"]);
	d_reason->set_editable(choice);
	d_cooldown->set_value(d["cooldown"]);
	d_cooldown->set_editable(!choice);
	d_cooldown->set_tooltip_text(choice ? TTR("Only a line in a pool has a cooldown.") : (pool ? TTR("The pool is not used again for this long, by anyone.") : TTR("This line is not said again for this long.")));
	String notes;
	const Array n = d["notes"];
	for (int i = 0; i < n.size(); i++) {
		String line = n[i];
		if (line.begins_with(" ")) {
			line = line.substr(1);
		}
		notes += (i ? "\n" : "") + line;
	}
	d_notes->set_text(notes);
	d_tags->set_text(pairs_to_text(d["tags"]));
	details_dialog->popup_centered();
}

void DialogueGraphView::_details_confirmed() {
	Dictionary spec;
	if (d_cond->is_editable()) {
		spec["cond"] = d_cond->get_text().strip_edges();
		spec["once"] = d_once->is_pressed();
	}
	if (!d_fallback->is_disabled()) {
		spec["fallback"] = d_fallback->is_pressed();
		spec["locked"] = d_locked->is_pressed();
		spec["locked_reason"] = d_reason->get_text();
	}
	if (d_cooldown->is_editable()) {
		spec["cooldown"] = d_cooldown->get_value();
		spec["actor_cooldown"] = d_actor_cooldown->get_value();
		spec["has_priority"] = d_priority_on->is_pressed();
		spec["priority"] = int(d_priority->get_value());
		spec["interrupt"] = d_interrupt->is_pressed();
		spec["hold"] = d_hold->is_pressed();
		if (d_weight->is_editable()) {
			spec["weight"] = d_weight->get_value();
		}
	}
	if (!d_notes->is_editable()) {
		op_update(details_sid, spec);
		return;
	}
	Array notes;
	const Vector<String> lines = d_notes->get_text().split("\n");
	for (const String &l : lines) {
		if (!l.strip_edges().is_empty()) {
			notes.push_back(l.begins_with(" ") ? l : " " + l);
		}
	}
	spec["notes"] = notes;
	spec["tags"] = pairs_from_text(d_tags->get_text());
	op_update(details_sid, spec);
}

void DialogueGraphView::_ask_speaker(int p_for_sid) {
	_ensure_dialogs();
	speaker_for_sid = p_for_sid;
	s_id->set_text(String());
	s_display->set_text(String());
	speaker_dialog->popup_centered();
	s_id->grab_focus();
}

void DialogueGraphView::_speaker_confirmed() {
	const String id = s_id->get_text().strip_edges();
	if (!is_identifier(id)) {
		_toast(TTR("A speaker's id is letters, digits and underscores."));
		return;
	}
	const String display = s_display->get_text().strip_edges();
	const int line = speaker_for_sid;
	_edit("Add speaker", [&]() {
		if (!known_speakers.has(id)) {
			op_add_speaker(id, display.is_empty() ? id.capitalize() : display);
		}
		if (line > 0) {
			Dictionary spec;
			spec["speaker"] = id;
			res->update_statement(line, spec);
		}
	});
}

void DialogueGraphView::_remove_top_pressed(int p_sid) {
	op_remove_top(p_sid);
}

void DialogueGraphView::_add_cast_pressed() {
	_ask_name("cast", 0, TTR("Use a cast file"), "res://dialogue/crew.cast", TTR("The path of a .cast file (speaker lines only)."));
}

void DialogueGraphView::_build_menu(int p_sid, bool p_else, const String &p_key) {
	_ensure_dialogs();
	menu->clear();
	menu_sid = p_sid;
	menu_else = p_else;
	menu_key = p_key;
	auto kinds = [&](const String &p_title, int p_base, const String &p_name) {
		PopupMenu *sub = memnew(PopupMenu);
		sub->set_name(p_name);
		for (int k = 0; k < KIND_COUNT; k++) {
			sub->add_item(TTR(KIND_LABELS[k]), p_base + k);
		}
		sub->connect(SceneStringName(id_pressed), callable_mp(this, &DialogueGraphView::_menu_id_pressed));
		menu->add_submenu_node_item(p_title, sub);
	};
	if (p_sid <= 0) {
		return;
	}
	const Stmt *s = res->get_tree().get(p_sid);
	if (!s) {
		return;
	}
	if (s->parent == nullptr) {
		// A node or a pool.
		menu->add_item(TTR("Play from here"), M_PLAY);
		if (s->type == ST_POOL) {
			menu->add_item(TTR("Bark rules..."), M_DETAILS);
		}
		menu->add_separator();
		kinds(TTR("Add to the end"), M_BASE_END, "end");
		menu->add_item(TTR("Rename..."), M_RENAME);
		menu->add_item(TTR("Duplicate..."), M_DUPLICATE_NODE);
		menu->add_item(TTR("Tidy all nodes"), M_ARRANGE);
		menu->add_separator();
		menu->add_item(TTR("Delete node"), M_DELETE_NODE);
		return;
	}
	if (!p_else) {
		kinds(TTR("Insert above"), M_BASE_ABOVE, "above");
	}
	kinds(TTR("Insert below"), M_BASE_BELOW, "below");
	if (p_else) {
		kinds(TTR("Add inside the else"), M_BASE_INSIDE, "inside");
	} else if (s->type == ST_CHOICE || s->type == ST_IF) {
		kinds(s->type == ST_IF ? TTR("Add inside the if") : TTR("Add inside the choice"), M_BASE_INSIDE, "inside");
	}
	if (s->type == ST_IF && !p_else && s->blocks.size() < 2) {
		menu->add_item(TTR("Add an else"), M_ADD_ELSE);
	}
	if (p_else) {
		menu->add_item(TTR("Remove the else"), M_REMOVE_ELSE);
	}
	if (s->type == ST_JUMP || s->type == ST_CALL) {
		String file, node;
		split_target(s->target, file, node);
		if (!file.is_empty()) {
			menu->add_item(TTR("Open that file"), M_OPEN_TARGET);
		}
	}
	if (!p_else) {
		menu->add_separator();
		menu->add_item(TTR("Move up"), M_UP);
		menu->add_item(TTR("Move down"), M_DOWN);
		if (s->type == ST_LINE || s->type == ST_CHOICE) {
			menu->add_item(TTR("Details..."), M_DETAILS);
		}
		menu->add_item(TTR("Move this and what follows into a new node..."), M_EXTRACT);
		menu->add_separator();
		menu->add_item(TTR("Delete"), M_DELETE);
	}
}

void DialogueGraphView::_open_menu_at(Control *p_button) {
	if (!menu || !p_button) {
		return;
	}
	menu->reset_size();
	menu->set_position(Vector2i(p_button->get_screen_position() + Vector2(0, p_button->get_size().y)));
	menu->popup();
}

void DialogueGraphView::_row_menu_pressed(int64_t p_row, int64_t p_button) {
	Control *row = ObjectDB::get_instance<Control>(ObjectID(p_row));
	Control *button = ObjectDB::get_instance<Control>(ObjectID(p_button));
	if (!row) {
		return;
	}
	GraphNode *gn = Object::cast_to<GraphNode>(row->get_parent());
	_build_menu(row->get_meta("sid", 0), row->get_meta("else", false), gn ? _key_of_node(gn) : String());
	_open_menu_at(button);
}

void DialogueGraphView::_entry_menu_pressed(const String &p_key, int64_t p_button) {
	Control *button = ObjectDB::get_instance<Control>(ObjectID(p_button));
	const Stmt *entry = _entry_for_key(p_key);
	if (!entry) {
		return;
	}
	_build_menu(entry->id, false, p_key);
	_open_menu_at(button);
}

void DialogueGraphView::_add_pressed(const String &p_key, const String &p_kind) {
	const Stmt *entry = _entry_for_key(p_key);
	if (!entry) {
		return;
	}
	if (!p_kind.is_empty()) {
		op_add(p_kind, entry->id, 0, -1);
		return;
	}
	_ensure_dialogs();
	menu->clear();
	menu_sid = entry->id;
	menu_else = false;
	menu_key = p_key;
	for (int k = 2; k < KIND_COUNT; k++) {
		menu->add_item(TTR(KIND_LABELS[k]), M_BASE_END + k);
	}
	menu->reset_size();
	menu->set_position(Vector2i(get_screen_position() + get_local_mouse_position()));
	menu->popup();
}

void DialogueGraphView::_menu_id_pressed(int p_id) {
	if (res.is_null()) {
		return;
	}
	const int sid = menu_sid;
	const bool else_row = menu_else;
	if (p_id >= M_BASE_END && p_id < M_BASE_END + KIND_COUNT) {
		op_add(KINDS[p_id - M_BASE_END], sid, 0, -1);
		return;
	}
	if (p_id >= M_BASE_ELSE && p_id < M_BASE_ELSE + KIND_COUNT) {
		op_add(KINDS[p_id - M_BASE_ELSE], sid, 1, -1);
		return;
	}
	if ((p_id >= M_BASE_ABOVE && p_id < M_BASE_ABOVE + KIND_COUNT) || (p_id >= M_BASE_BELOW && p_id < M_BASE_BELOW + KIND_COUNT) || (p_id >= M_BASE_INSIDE && p_id < M_BASE_INSIDE + KIND_COUNT)) {
		const int where = p_id >= M_BASE_INSIDE ? W_INSIDE : (p_id >= M_BASE_BELOW ? W_BELOW : W_ABOVE);
		const int k = p_id - (where == W_INSIDE ? M_BASE_INSIDE : (where == W_BELOW ? M_BASE_BELOW : M_BASE_ABOVE));
		int parent = 0, block = 0, index = -1;
		if (_slot_for(sid, else_row, where, KINDS[k], parent, block, index)) {
			op_add(KINDS[k], parent, block, index);
		}
		return;
	}
	const Stmt *s = res->get_tree().get(sid);
	switch (p_id) {
		case M_UP:
			op_move_by(sid, -1);
			break;
		case M_DOWN:
			op_move_by(sid, 1);
			break;
		case M_DELETE:
			op_remove(sid);
			break;
		case M_DETAILS:
			_open_details(sid);
			break;
		case M_ADD_ELSE:
			op_add_else(sid);
			break;
		case M_REMOVE_ELSE:
			op_remove_else(sid);
			break;
		case M_EXTRACT:
			_ask_name("extract", sid, TTR("Move into a new node"), _unique_node_name("scene"), TTR("This line and everything after it in its block move to a new node, and a jump to it stays behind."));
			break;
		case M_PLAY:
			if (s) {
				emit_signal(SNAME("play_requested"), menu_key);
			}
			break;
		case M_RENAME:
			if (s) {
				_ask_name("rename", sid, TTR("Rename node"), s->name, TTR("Every jump to it follows."));
			}
			break;
		case M_DUPLICATE_NODE:
			if (s) {
				_ask_name("duplicate", sid, TTR("Duplicate node"), _unique_node_name(s->name + "_copy"), String());
			}
			break;
		case M_DELETE_NODE:
			op_delete_node(sid);
			break;
		case M_ARRANGE:
			op_arrange();
			break;
		case M_NEW_NODE_HERE:
			_ask_name("node", 0, TTR("New node"), _unique_node_name("node"), TTR("A name the other nodes jump to."));
			break;
		case M_OPEN_TARGET:
			if (s) {
				emit_signal(SNAME("open_file_requested"), s->target);
			}
			break;
		default:
			break;
	}
}

bool DialogueGraphView::_slot_for(int p_sid, bool p_else_row, int p_where, const String &p_kind, int &r_parent, int &r_block, int &r_index) const {
	const Stmt *s = res->get_tree().get(p_sid);
	if (!s) {
		return false;
	}
	if (p_where == W_INSIDE) {
		if (p_else_row) {
			r_parent = s->id;
			r_block = 1;
			r_index = -1;
			return true;
		}
		if (s->type == ST_CHOICE || s->type == ST_IF || s->type == ST_NODE || s->type == ST_POOL) {
			r_parent = s->id;
			r_block = 0;
			r_index = -1;
			return true;
		}
		return false;
	}
	if (p_else_row) {
		if (p_where == W_BELOW) {
			r_parent = s->id;
			r_block = 1;
			r_index = 0;
			return true;
		}
		return false;
	}
	const Stmt *ref = s;
	if (s->parent && s->parent->type == ST_CHOICES && p_kind != "choice") {
		ref = s->parent;
	}
	if (!ref->parent) {
		return false;
	}
	r_parent = ref->parent->id;
	r_block = ref->parent_block;
	r_index = _index_in_block(ref) + (p_where == W_BELOW ? 1 : 0);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Operations

String DialogueGraphView::_default_speaker(int p_parent, int p_block, int p_index) {
	const Tree &tree = res->get_tree();
	const Stmt *ps = p_parent > 0 ? tree.get(p_parent) : nullptr;
	// The speaker of the line before, in this block and then in the blocks around it.
	const Stmt *owner = ps;
	int block = p_block;
	int limit = p_index;
	while (true) {
		const Stmt::Block *b = owner ? (block < (int)owner->blocks.size() ? &owner->blocks[block] : nullptr) : &tree.root;
		if (b) {
			const int end = limit < 0 || limit > (int)b->size() ? (int)b->size() : limit;
			for (int i = end - 1; i >= 0; i--) {
				if ((*b)[i]->type == ST_LINE) {
					return (*b)[i]->speaker;
				}
			}
		}
		if (!owner) {
			break;
		}
		limit = _index_in_block(owner);
		block = owner->parent_block;
		owner = owner->parent;
	}
	if (!known_speakers.is_empty()) {
		return known_speakers[0];
	}
	return String();
}

int DialogueGraphView::_create(const String &p_kind, int p_parent, int p_block, int p_index, const String &p_hint) {
	Tree &tree = res->get_tree_mutable();
	Stmt *ps = p_parent > 0 ? tree.get(p_parent) : nullptr;
	ERR_FAIL_COND_V(p_parent > 0 && !ps, 0);
	Dictionary d;
	if (p_kind == "choice") {
		d["type"] = "choice";
		d["text"] = TTR("Choice");
		if (ps && ps->type == ST_CHOICES) {
			return res->add_statement(p_parent, 0, p_index, d);
		}
		Stmt::Block *blk = tree.get_block(ps, p_block);
		ERR_FAIL_NULL_V(blk, 0);
		const int idx = p_index < 0 || p_index > (int)blk->size() ? (int)blk->size() : p_index;
		const Stmt *prev = idx > 0 ? (*blk)[idx - 1] : nullptr;
		const Stmt *next = idx < (int)blk->size() ? (*blk)[idx] : nullptr;
		if (prev && prev->type == ST_CHOICES) {
			return res->add_statement(prev->id, 0, -1, d);
		}
		if (next && next->type == ST_CHOICES) {
			return res->add_statement(next->id, 0, 0, d);
		}
		Dictionary g;
		g["type"] = "choices";
		const int gid = res->add_statement(p_parent, p_block, idx, g);
		return gid > 0 ? res->add_statement(gid, 0, -1, d) : 0;
	}
	d["type"] = p_kind;
	if (p_kind == "line") {
		String speaker = _default_speaker(p_parent, p_block, p_index);
		if (speaker.is_empty()) {
			speaker = "narrator";
			res->add_speaker(speaker, "Narrator");
			known_speakers.push_back(speaker);
		}
		d["speaker"] = speaker;
		d["text"] = "...";
	} else if (p_kind == "if") {
		d["expr"] = "true";
	} else if (p_kind == "set") {
		d["name"] = "flag";
		d["op"] = "=";
		d["expr"] = "true";
	} else if (p_kind == "do") {
		d["expr"] = "null";
	} else if (p_kind == "cue") {
		d["name"] = "cue_name";
	} else if (p_kind == "jump") {
		d["target"] = p_hint.is_empty() ? String("END") : p_hint;
	} else if (p_kind == "call") {
		String first = "start";
		for (uint32_t i = 0; i < tree.root.size(); i++) {
			if (tree.root[i]->type == ST_NODE || tree.root[i]->type == ST_POOL) {
				first = tree.root[i]->name;
				break;
			}
		}
		d["target"] = p_hint.is_empty() ? first : p_hint;
	} else if (p_kind == "comment") {
		d["text"] = " note";
	} else {
		ERR_FAIL_V_MSG(0, vformat("Dialogue: '%s' is not a kind of statement the graph can add.", p_kind));
	}
	return res->add_statement(p_parent, p_block, p_index, d);
}

int DialogueGraphView::op_add(const String &p_kind, int p_parent, int p_block, int p_index) {
	int id = 0;
	_edit(vformat(TTR("Add %s"), p_kind), [&]() {
		id = _create(p_kind, p_parent, p_block, p_index);
		const Stmt *s = id > 0 ? res->get_tree().get(id) : nullptr;
		if (s) {
			pending_focus_path = _path_of(s);
		}
	});
	return id;
}

int DialogueGraphView::op_add_node(const String &p_name, const Vector2 &p_position, bool p_pool, bool p_with_line) {
	int id = 0;
	_edit(p_pool ? TTR("Add pool") : TTR("Add node"), [&]() {
		const String name = p_name.is_empty() ? _unique_node_name(p_pool ? "pool" : "node") : p_name;
		if (!is_identifier(name)) {
			return;
		}
		id = p_pool ? res->add_pool(name) : res->add_node(name);
		if (id > 0 && p_with_line) {
			_create("line", id, 0, -1);
		}
		if (id > 0 && !Math::is_nan(p_position.x)) {
			res->set_node_position(_key_for_entry_id(id), p_position);
		}
	});
	return id;
}

bool DialogueGraphView::op_rename_node(const String &p_old, const String &p_new) {
	if (!is_identifier(p_new) || p_old == p_new) {
		return false;
	}
	return _edit(TTR("Rename node"), [&]() {
		res->rename_node(p_old, p_new);
	});
}

bool DialogueGraphView::op_delete_node(int p_entry_id) {
	const Stmt *s = res->get_tree().get(p_entry_id);
	if (!s || s->parent) {
		return false;
	}
	return _edit(TTR("Delete node"), [&]() {
		const String key = _key_for_entry_id(p_entry_id);
		res->remove_statement(p_entry_id);
		res->remove_node_position(key);
	});
}

bool DialogueGraphView::op_set_guard(int p_entry_id, const String &p_when) {
	Dictionary spec;
	spec["expr"] = p_when;
	return op_update(p_entry_id, spec);
}

void DialogueGraphView::_clone_block(const Stmt::Block &p_block, int p_dst_parent, int p_dst_block) {
	for (uint32_t i = 0; i < p_block.size(); i++) {
		Dictionary spec = res->get_statement(p_block[i]->id);
		Array drop;
		drop.push_back("id");
		drop.push_back("line");
		drop.push_back("column");
		drop.push_back("blocks");
		for (int k = 0; k < drop.size(); k++) {
			spec.erase(drop[k]);
		}
		Dictionary tags = spec["tags"];
		tags.erase("id"); // a copy gets its own line ID
		spec["tags"] = tags;
		const int id = res->add_statement(p_dst_parent, p_dst_block, -1, spec);
		for (uint32_t b = 0; id > 0 && b < p_block[i]->blocks.size(); b++) {
			_clone_block(p_block[i]->blocks[b], id, b);
		}
	}
}

int DialogueGraphView::op_duplicate_node(int p_entry_id) {
	int id = 0;
	_edit(TTR("Duplicate node"), [&]() {
		const Stmt *src = res->get_tree().get(p_entry_id);
		if (!src || src->parent) {
			return;
		}
		const String name = _unique_node_name(src->name + "_copy");
		Dictionary d;
		d["type"] = src->type == ST_POOL ? "pool" : "node";
		d["name"] = name;
		d["expr"] = src->expr;
		id = res->add_statement(0, 0, _index_in_block(src) + 1, d);
		if (id > 0 && !src->blocks.is_empty()) {
			_clone_block(src->blocks[0], id, 0);
		}
		if (id > 0) {
			double x = 0.0, y = 0.0;
			bool found = false;
			res->get_tree().get_layout(_key_for_entry_id(p_entry_id), x, y, found);
			if (found) {
				res->set_node_position(_key_for_entry_id(id), Vector2(x + 60, y + 60));
			}
		}
	});
	return id;
}

bool DialogueGraphView::op_update(int p_sid, const Dictionary &p_spec, EditKind p_kind) {
	if (!res->get_tree().get(p_sid)) {
		return false;
	}
	return _edit(TTR("Edit"), [&]() { res->update_statement(p_sid, p_spec); }, p_kind);
}

bool DialogueGraphView::op_remove(int p_sid) {
	const Stmt *s = res->get_tree().get(p_sid);
	if (!s) {
		return false;
	}
	return _edit(TTR("Delete"), [&]() {
		const Stmt *group = s->parent && s->parent->type == ST_CHOICES ? s->parent : nullptr;
		const int group_id = group ? group->id : 0;
		res->remove_statement(p_sid);
		const Stmt *g = group_id ? res->get_tree().get(group_id) : nullptr;
		if (g && g->blocks[0].is_empty()) {
			res->remove_statement(group_id);
		}
	});
}

bool DialogueGraphView::op_move(int p_sid, int p_parent, int p_block, int p_index) {
	return _edit(TTR("Move"), [&]() {
		res->move_statement(p_sid, p_parent, p_block, p_index);
	});
}

bool DialogueGraphView::op_move_by(int p_sid, int p_delta) {
	const Stmt *s = res->get_tree().get(p_sid);
	if (!s || !s->parent) {
		return false;
	}
	const Stmt::Block &b = s->parent->blocks[s->parent_block];
	const int at = _index_in_block(s);
	const int to = at + p_delta;
	if (to < 0 || to >= (int)b.size()) {
		return false;
	}
	return op_move(p_sid, s->parent->id, s->parent_block, p_delta > 0 ? to + 1 : to);
}

int DialogueGraphView::op_add_else(int p_if_id) {
	const Stmt *s = res->get_tree().get(p_if_id);
	if (!s || s->type != ST_IF || s->blocks.size() > 1) {
		return 0;
	}
	int id = 0;
	_edit(TTR("Add else"), [&]() {
		id = _create("line", p_if_id, 1, 0);
		const Stmt *n = id > 0 ? res->get_tree().get(id) : nullptr;
		if (n) {
			pending_focus_path = _path_of(n);
		}
	});
	return id;
}

bool DialogueGraphView::op_remove_else(int p_if_id) {
	const Stmt *s = res->get_tree().get(p_if_id);
	if (!s || s->type != ST_IF || s->blocks.size() < 2) {
		return false;
	}
	return _edit(TTR("Remove else"), [&]() {
		Vector<int> kids;
		for (uint32_t i = 0; i < s->blocks[1].size(); i++) {
			kids.push_back(s->blocks[1][i]->id);
		}
		for (int k : kids) {
			res->remove_statement(k);
		}
		Stmt *m = res->get_tree_mutable().get(p_if_id);
		if (m) {
			m->blocks.resize(1);
		}
		res->update_statement(p_if_id, Dictionary()); // says the tree changed
	});
}

bool DialogueGraphView::op_set_target(int p_jump_id, const String &p_target) {
	const Stmt *s = res->get_tree().get(p_jump_id);
	if (!s || (s->type != ST_JUMP && s->type != ST_CALL)) {
		return false;
	}
	Dictionary spec;
	spec["target"] = p_target;
	return op_update(p_jump_id, spec);
}

int DialogueGraphView::op_add_wired_node(int p_jump_id, const String &p_name, const Vector2 &p_position) {
	int id = 0;
	_edit(TTR("Add node and wire"), [&]() {
		id = op_add_node(p_name, p_position);
		if (id > 0) {
			Dictionary spec;
			spec["target"] = res->get_tree().get(id)->name;
			res->update_statement(p_jump_id, spec);
		}
	});
	return id;
}

int DialogueGraphView::op_extract(int p_sid, int p_count, const String &p_new_name) {
	Tree &tree = res->get_tree_mutable();
	Stmt *s = tree.get(p_sid);
	if (!s || !s->parent || !is_identifier(p_new_name)) {
		return 0;
	}
	if (s->type == ST_CHOICE && s->parent->type == ST_CHOICES) {
		s = s->parent;
	}
	if (!s->parent) {
		return 0;
	}
	int id = 0;
	_edit(TTR("Move into a new node"), [&]() {
		Stmt *parent = s->parent;
		const int block = s->parent_block;
		const Stmt::Block &b = parent->blocks[block];
		const int at = _index_in_block(s);
		const int n = p_count < 0 ? (int)b.size() - at : MIN(p_count, (int)b.size() - at);
		Vector<int> moving;
		for (int i = 0; i < n; i++) {
			moving.push_back(b[at + i]->id);
		}
		const int parent_id = parent->id;
		const Stmt *top = parent;
		while (top->parent) {
			top = top->parent;
		}
		const int top_id = top->id;
		const String top_key = _key_for_entry_id(top_id);
		id = res->add_node(p_new_name, String(), _index_in_block(top) + 1);
		if (id <= 0) {
			return;
		}
		for (int m : moving) {
			res->move_statement(m, id, 0, -1);
		}
		res->add_jump(parent_id, p_new_name, block, at);
		double x = 0.0, y = 0.0;
		bool found = false;
		res->get_tree().get_layout(top_key, x, y, found);
		if (found) {
			res->set_node_position(_key_for_entry_id(id), Vector2(x + 420, y));
		}
	});
	return id;
}

int DialogueGraphView::op_add_speaker(const String &p_id, const String &p_display, const Dictionary &p_props) {
	if (!is_identifier(p_id)) {
		return 0;
	}
	int id = 0;
	_edit(TTR("Add speaker"), [&]() {
		id = res->add_speaker(p_id, p_display, p_props);
	});
	return id;
}

bool DialogueGraphView::op_remove_top(int p_sid) {
	const Stmt *s = res->get_tree().get(p_sid);
	if (!s || s->parent || (s->type != ST_SPEAKER && s->type != ST_USE_CAST)) {
		return false;
	}
	return _edit(TTR("Remove"), [&]() {
		res->remove_statement(p_sid);
	});
}

int DialogueGraphView::op_add_cast(const String &p_path) {
	if (p_path.strip_edges().is_empty()) {
		return 0;
	}
	int id = 0;
	_edit(TTR("Use cast file"), [&]() {
		int at = 0;
		for (uint32_t i = 0; i < res->get_tree().root.size(); i++) {
			if (res->get_tree().root[i]->type == ST_USE_CAST) {
				at = i + 1;
			}
		}
		Dictionary d;
		d["type"] = "use_cast";
		d["name"] = p_path.strip_edges();
		id = res->add_statement(0, 0, at, d);
	});
	return id;
}

void DialogueGraphView::op_set_position(const String &p_key, const Vector2 &p_position) {
	_edit(TTR("Move node"), [&]() { res->set_node_position(p_key, p_position); }, EDIT_LAYOUT);
	HashMap<String, EntryView>::Iterator it = views.find(p_key);
	if (it) {
		it->value.node->set_position_offset(p_position);
	} else if (p_key == "~cast" && cast_node) {
		cast_node->set_position_offset(p_position);
	}
	auto_positions.erase(p_key);
}

void DialogueGraphView::op_arrange() {
	HashMap<String, Vector2> sizes;
	for (const KeyValue<String, EntryView> &kv : views) {
		const Vector2 minimum = kv.value.node->get_combined_minimum_size();
		sizes[kv.key] = Vector2(MAX(kv.value.node->get_size().x, minimum.x), MAX(kv.value.node->get_size().y, minimum.y));
	}
	const Vector<Tree::LayoutEntry> all = res->get_tree().compute_layout(sizes, true);
	_edit(TTR("Tidy nodes"), [&]() {
		for (int i = 0; i < all.size(); i++) {
			res->set_node_position(all[i].name, Vector2(all[i].x, all[i].y));
		} }, EDIT_LAYOUT);
	for (int i = 0; i < all.size(); i++) {
		HashMap<String, EntryView>::Iterator it = views.find(all[i].name);
		if (it) {
			it->value.node->set_position_offset(Vector2(all[i].x, all[i].y));
		}
	}
	auto_positions.clear();
}

void DialogueGraphView::ask_rename(const String &p_key) {
	const Stmt *entry = res.is_valid() ? _entry_for_key(p_key) : nullptr;
	if (entry) {
		_ask_name("rename", entry->id, TTR("Rename node"), entry->name, TTR("Every jump to it follows."));
	}
}

void DialogueGraphView::ask_extract(int p_sid, int p_count) {
	const Stmt *s = res.is_valid() ? res->get_tree().get(p_sid) : nullptr;
	if (!s || !s->parent) {
		_toast(TTR("Put the cursor on a line inside a node."));
		return;
	}
	extract_count = p_count;
	_ask_name("extract", p_sid, TTR("Move into a new node"), _unique_node_name("scene"), TTR("The chosen lines move to a new node, and a jump to it stays behind."));
}

void DialogueGraphView::ask_new_node(const Vector2 &p_position) {
	if (res.is_null()) {
		return;
	}
	release_position = p_position;
	_ask_name("node", 0, TTR("New node"), _unique_node_name("node"), TTR("A name the other nodes jump to."));
}

Vector2 DialogueGraphView::get_view_center() const {
	return (get_scroll_offset() + get_size() / 2.0) / get_zoom();
}

int DialogueGraphView::count_siblings_in_lines(int p_sid, int p_to_line) const {
	const Stmt *s = res->get_tree().get(p_sid);
	if (!s || !s->parent) {
		return 0;
	}
	if (s->type == ST_CHOICE && s->parent->type == ST_CHOICES) {
		s = s->parent;
	}
	if (!s->parent) {
		return 0;
	}
	const Stmt::Block &b = s->parent->blocks[s->parent_block];
	const int at = _index_in_block(s);
	int n = 0;
	for (int i = at; i < (int)b.size() && (i == at || b[i]->line <= p_to_line); i++) {
		n++;
	}
	return n;
}

int DialogueGraphView::op_add_line_ids() {
	int n = 0;
	_edit(TTR("Add line IDs"), [&]() {
		n = res->assign_line_ids();
	});
	return n;
}

// ---------------------------------------------------------------------------------------------------------------------------
// What the graph itself reports

void DialogueGraphView::_on_connection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) {
	GraphNode *from = Object::cast_to<GraphNode>(get_node_or_null(NodePath(p_from)));
	GraphNode *to = Object::cast_to<GraphNode>(get_node_or_null(NodePath(p_to)));
	if (!from || !to || res.is_null()) {
		return;
	}
	HashMap<String, EntryView>::Iterator it = views.find(_key_of_node(from));
	const Stmt *target = _entry_for_key(_key_of_node(to));
	if (!it || !target || p_from_port < 0 || p_from_port >= it->value.out_rows.size()) {
		return;
	}
	op_set_target(it->value.out_rows[p_from_port], target->name);
}

void DialogueGraphView::_on_disconnection_request(const StringName &p_from, int p_from_port, const StringName &p_to, int p_to_port) {
	GraphNode *from = Object::cast_to<GraphNode>(get_node_or_null(NodePath(p_from)));
	if (!from || res.is_null()) {
		return;
	}
	HashMap<String, EntryView>::Iterator it = views.find(_key_of_node(from));
	if (!it || p_from_port < 0 || p_from_port >= it->value.out_rows.size()) {
		return;
	}
	op_set_target(it->value.out_rows[p_from_port], "END");
}

void DialogueGraphView::_on_connection_to_empty(const StringName &p_from, int p_from_port, const Vector2 &p_position) {
	GraphNode *from = Object::cast_to<GraphNode>(get_node_or_null(NodePath(p_from)));
	if (!from || res.is_null()) {
		return;
	}
	HashMap<String, EntryView>::Iterator it = views.find(_key_of_node(from));
	if (!it || p_from_port < 0 || p_from_port >= it->value.out_rows.size()) {
		return;
	}
	release_position = (get_scroll_offset() + p_position) / get_zoom();
	_ask_name("wire", it->value.out_rows[p_from_port], TTR("New node"), _unique_node_name("node"), TTR("A new node, wired from that jump."));
}

void DialogueGraphView::_on_delete_request(const TypedArray<StringName> &p_nodes) {
	if (res.is_null()) {
		return;
	}
	Vector<int> ids;
	for (int i = 0; i < p_nodes.size(); i++) {
		GraphNode *gn = Object::cast_to<GraphNode>(get_node_or_null(NodePath(StringName(p_nodes[i]))));
		const Stmt *entry = gn ? _entry_for_key(_key_of_node(gn)) : nullptr;
		if (entry) {
			ids.push_back(entry->id);
		}
	}
	if (ids.is_empty()) {
		return;
	}
	_edit(ids.size() == 1 ? TTR("Delete node") : TTR("Delete nodes"), [&]() {
		for (int id : ids) {
			op_delete_node(id);
		}
	});
}

void DialogueGraphView::_on_end_node_move() {
	if (res.is_null()) {
		return;
	}
	struct Moved {
		String key;
		Vector2 position;
	};
	Vector<Moved> moved;
	for (const KeyValue<String, EntryView> &kv : views) {
		if (kv.value.node->is_selected()) {
			Moved m;
			m.key = kv.key;
			m.position = kv.value.node->get_position_offset();
			moved.push_back(m);
		}
	}
	if (cast_node && cast_node->is_selected()) {
		Moved m;
		m.key = "~cast";
		m.position = cast_node->get_position_offset();
		moved.push_back(m);
	}
	if (moved.is_empty()) {
		return;
	}
	_edit(TTR("Move nodes"), [&]() {
		for (const Moved &m : moved) {
			res->set_node_position(m.key, m.position);
		} }, EDIT_LAYOUT);
	for (const Moved &m : moved) {
		auto_positions.erase(m.key);
	}
}

void DialogueGraphView::_on_node_selected(Node *p_node) {
	if (res.is_null() || refreshing) {
		return;
	}
	const String key = _key_of_node(p_node);
	if (key.is_empty() || key == "~cast" || key == pending_select_key) {
		return;
	}
	const Stmt *entry = _entry_for_key(key);
	if (entry) {
		emit_signal(SNAME("entry_picked"), key, entry->line);
	}
}

void DialogueGraphView::_on_popup_request(const Vector2 &p_position) {
	if (res.is_null()) {
		return;
	}
	_ensure_dialogs();
	menu->clear();
	menu_sid = 0;
	menu->add_item(TTR("New node here..."), M_NEW_NODE_HERE);
	menu->add_item(TTR("Tidy all nodes"), M_ARRANGE);
	release_position = (get_scroll_offset() + p_position) / get_zoom();
	menu->reset_size();
	menu->set_position(Vector2i(get_screen_position() + p_position));
	menu->popup();
}

void DialogueGraphView::_notification(int p_what) {
	if (p_what == NOTIFICATION_PREDELETE) {
		views.clear();
	}
}

void DialogueGraphView::_bind_methods() {
	ADD_SIGNAL(MethodInfo("before_edit"));
	ADD_SIGNAL(MethodInfo("edited", PropertyInfo(Variant::STRING, "label"), PropertyInfo(Variant::STRING, "before"), PropertyInfo(Variant::STRING, "after"), PropertyInfo(Variant::INT, "kind")));
	ADD_SIGNAL(MethodInfo("entry_picked", PropertyInfo(Variant::STRING, "key"), PropertyInfo(Variant::INT, "line")));
	ADD_SIGNAL(MethodInfo("play_requested", PropertyInfo(Variant::STRING, "key")));
	ADD_SIGNAL(MethodInfo("open_file_requested", PropertyInfo(Variant::STRING, "target")));
	ADD_SIGNAL(MethodInfo("toast", PropertyInfo(Variant::STRING, "message")));
}

DialogueGraphView::DialogueGraphView() {
	set_right_disconnects(true);
	set_minimap_enabled(true);
	set_h_size_flags(SIZE_EXPAND_FILL);
	set_v_size_flags(SIZE_EXPAND_FILL);
	connect("connection_request", callable_mp(this, &DialogueGraphView::_on_connection_request));
	connect("disconnection_request", callable_mp(this, &DialogueGraphView::_on_disconnection_request));
	connect("connection_to_empty", callable_mp(this, &DialogueGraphView::_on_connection_to_empty));
	connect("delete_nodes_request", callable_mp(this, &DialogueGraphView::_on_delete_request));
	connect("end_node_move", callable_mp(this, &DialogueGraphView::_on_end_node_move));
	connect("node_selected", callable_mp(this, &DialogueGraphView::_on_node_selected));
	connect("popup_request", callable_mp(this, &DialogueGraphView::_on_popup_request));
}
